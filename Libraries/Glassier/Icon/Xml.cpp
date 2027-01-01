#include "Icon/Xml.h"

#include <cstdint>
#include <optional>

namespace Glassier::Icon {

namespace {

constexpr int kDeepest = 256;

struct Reader {
    std::string_view text;
    std::size_t at = 0;

    bool Ends() const { return at >= text.size(); }
    bool Takes(std::string_view word) {
        if (!text.substr(at).starts_with(word)) return false;
        at += word.size();
        return true;
    }
    bool Skips(std::string_view to) {
        const std::size_t found = text.find(to, at);
        at = found == std::string_view::npos ? text.size() : found + to.size();
        return found != std::string_view::npos;
    }
    void Spaces() {
        while (!Ends() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\n' || text[at] == '\r')) ++at;
    }
    std::string_view Name() {
        const std::size_t from = at;
        while (!Ends() && std::string_view(" \t\r\n/>=<\"'").find(text[at]) == std::string_view::npos) ++at;
        return text.substr(from, at - from);
    }
};

//@own: a character's bytes
void Append(std::string& out, std::uint32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += static_cast<char>(0xC0 | (c >> 6)), out += static_cast<char>(0x80 | (c & 63));
    else if (c < 0x10000) out += static_cast<char>(0xE0 | (c >> 12)), out += static_cast<char>(0x80 | ((c >> 6) & 63)), out += static_cast<char>(0x80 | (c & 63));
    else if (c < 0x110000) out += static_cast<char>(0xF0 | (c >> 18)), out += static_cast<char>(0x80 | ((c >> 12) & 63)), out += static_cast<char>(0x80 | ((c >> 6) & 63)), out += static_cast<char>(0x80 | (c & 63));
}

//@own: a text with its entities read
std::string Decoded(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const std::size_t end = raw[i] == '&' ? raw.find(';', i) : std::string_view::npos;
        if (end == std::string_view::npos || end - i > 10) {
            out += raw[i];
            continue;
        }
        const std::string_view name = raw.substr(i + 1, end - i - 1);
        if (name == "amp") out += '&';
        else if (name == "lt") out += '<';
        else if (name == "gt") out += '>';
        else if (name == "quot") out += '"';
        else if (name == "apos") out += '\'';
        else if (name.starts_with('#')) {
            const bool hex = name.size() > 1 && (name[1] == 'x' || name[1] == 'X');
            std::uint32_t c = 0;
            for (const char digit : name.substr(hex ? 2 : 1)) {
                const int value = digit >= '0' && digit <= '9' ? digit - '0' : hex && (digit | 32) >= 'a' && (digit | 32) <= 'f' ? (digit | 32) - 'a' + 10 : 0;
                c = c * (hex ? 16u : 10u) + static_cast<std::uint32_t>(value);
            }
            Append(out, c);
        }
        i = end;
    }
    return out;
}

//@own: what stands before, between and after elements and is none
bool SkipsAside(Reader& reader) {
    if (reader.Takes("<!--")) return reader.Skips("-->");
    if (reader.Takes("<?")) return reader.Skips("?>");
    if (!reader.Takes("<!DOCTYPE")) return false;
    int inside = 0;
    for (; !reader.Ends(); ++reader.at) {
        const char c = reader.text[reader.at];
        if (c == '[') ++inside;
        else if (c == ']') --inside;
        else if (c == '>' && inside <= 0) return ++reader.at, true;
    }
    return false;
}

//@own: a name without its prefix
std::string Plain(std::string_view name) {
    const std::size_t colon = name.find(':');
    return std::string(colon == std::string_view::npos ? name : name.substr(colon + 1));
}

//@own: an element from behind its opening sign
std::optional<XmlElement> Element(Reader& reader, int depth) {
    if (depth > kDeepest) return std::nullopt;
    XmlElement element;
    const std::string_view name = reader.Name();
    if (name.empty()) return std::nullopt;
    element.name = Plain(name);
    while (true) {
        reader.Spaces();
        if (reader.Takes("/>")) return element;
        if (reader.Takes(">")) break;
        const std::string_view key = reader.Name();
        reader.Spaces();
        if (key.empty() || !reader.Takes("=")) return std::nullopt;
        reader.Spaces();
        if (reader.Ends() || (reader.text[reader.at] != '"' && reader.text[reader.at] != '\'')) return std::nullopt;
        const char quote = reader.text[reader.at++];
        const std::size_t end = reader.text.find(quote, reader.at);
        if (end == std::string_view::npos) return std::nullopt;
        element.attributes.emplace_back(Plain(key), Decoded(reader.text.substr(reader.at, end - reader.at)));
        reader.at = end + 1;
    }
    while (!reader.Ends()) {
        const std::size_t sign = reader.text.find('<', reader.at);
        if (sign == std::string_view::npos) return std::nullopt;
        element.text += Decoded(reader.text.substr(reader.at, sign - reader.at));
        reader.at = sign;
        if (reader.Takes("</")) {
            if (reader.Name() != name) return std::nullopt;
            return reader.Skips(">") ? std::optional(std::move(element)) : std::nullopt;
        }
        if (reader.Takes("<![CDATA[")) {
            const std::size_t from = reader.at;
            if (!reader.Skips("]]>")) return std::nullopt;
            element.text += reader.text.substr(from, reader.at - 3 - from);
        } else if (!SkipsAside(reader)) {
            ++reader.at;
            std::optional<XmlElement> child = Element(reader, depth + 1);
            if (!child) return std::nullopt;
            element.children.push_back(std::move(*child));
        }
    }
    return std::nullopt;
}

} // namespace

//@own: an attribute's text by its name, null without it
const std::string* XmlElement::Attribute(std::string_view wanted) const {
    for (const auto& [key, value] : attributes)
        if (key == wanted) return &value;
    return nullptr;
}

//@own: the document's one element
std::unique_ptr<XmlElement> ReadXml(std::string_view text) {
    Reader reader{text};
    reader.Takes("\xEF\xBB\xBF");
    while (true) {
        reader.Spaces();
        if (reader.Ends() || reader.text[reader.at] != '<') return nullptr;
        if (SkipsAside(reader)) continue;
        ++reader.at;
        std::optional<XmlElement> root = Element(reader, 0);
        return root ? std::make_unique<XmlElement>(std::move(*root)) : nullptr;
    }
}

} // namespace Glassier::Icon
