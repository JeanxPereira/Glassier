#include <Glassier/Asset/PropertyList.h>

#include <bit>
#include <charconv>
#include <cstdlib>
#include <cstring>

namespace Glassier::Asset {

namespace {

//@own: false, with `reason` in *error
bool Fail(std::string* error, std::string reason) {
    if (error != nullptr) *error = std::move(reason);
    return false;
}

//@own: a code point as UTF-8
void Append(std::string& out, std::uint32_t code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (code >> 18));
        out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

} // namespace

//@own: Apple's published bplist00 layout: the trailer's sizes, the top object, the offset table
PropertyList::PropertyList(std::span<const std::uint8_t> file) : file_(file) {
    if (file.size() < 8 + 32 || std::string(file.begin(), file.begin() + 8) != "bplist00") return;
    const std::size_t trailer = file.size() - 32;
    offsetSize_ = file[trailer + 6];
    refSize_ = file[trailer + 7];
    count_ = Integer(trailer + 8, 8);
    top_ = Integer(trailer + 16, 8);
    table_ = Integer(trailer + 24, 8);
    valid_ = offsetSize_ >= 1 && offsetSize_ <= 8 && refSize_ >= 1 && refSize_ <= 8 && count_ > 0 && top_ < count_ &&
             table_ + count_ * offsetSize_ <= trailer;
}

//@own: a dictionary marker (0xD), its length, its key references then its value references
bool PropertyList::Dictionary(std::uint64_t index, std::vector<std::pair<std::uint64_t, std::uint64_t>>* entries, std::string* error) const {
    std::size_t at = 0;
    if (!Locate(index, &at, error)) return false;
    if ((file_[at] & 0xF0) != 0xD0) return Fail(error, "object " + std::to_string(index) + " is not a dictionary");
    std::uint64_t n = 0;
    if (!Length(&at, &n, error)) return false;
    if (at + 2 * n * refSize_ > file_.size()) return Fail(error, "a dictionary runs past the file");
    entries->clear();
    for (std::uint64_t i = 0; i < n; ++i) entries->emplace_back(Integer(at + i * refSize_, refSize_), Integer(at + (n + i) * refSize_, refSize_));
    return true;
}

//@own: an ASCII (0x5) or UTF-16BE (0x6) string marker, its length, its units
bool PropertyList::Text(std::uint64_t index, std::string* out, std::string* error) const {
    std::size_t at = 0;
    if (!Locate(index, &at, error)) return false;
    const std::uint8_t kind = file_[at] & 0xF0;
    if (kind != 0x50 && kind != 0x60) return Fail(error, "object " + std::to_string(index) + " is not a string");
    std::uint64_t n = 0;
    if (!Length(&at, &n, error)) return false;
    out->clear();
    if (kind == 0x50) {
        if (at + n > file_.size()) return Fail(error, "a string runs past the file");
        out->assign(file_.begin() + static_cast<std::ptrdiff_t>(at), file_.begin() + static_cast<std::ptrdiff_t>(at + n));
        return true;
    }
    if (at + 2 * n > file_.size()) return Fail(error, "a string runs past the file");
    for (std::uint64_t i = 0; i < n; ++i) {
        std::uint32_t unit = static_cast<std::uint32_t>(Integer(at + 2 * i, 2));
        if (unit >= 0xD800 && unit < 0xDC00 && i + 1 < n) {
            const std::uint32_t low = static_cast<std::uint32_t>(Integer(at + 2 * (i + 1), 2));
            if (low >= 0xDC00 && low < 0xE000) {
                unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            }
        }
        Append(*out, unit);
    }
    return true;
}

//@own: a big-endian unsigned integer of `size` bytes at `at`
std::uint64_t PropertyList::Integer(std::size_t at, std::size_t size) const {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size && at + i < file_.size(); ++i) value = (value << 8) | file_[at + i];
    return value;
}

//@own: the offset of object `index`'s marker
bool PropertyList::Locate(std::uint64_t index, std::size_t* at, std::string* error) const {
    if (index >= count_) return Fail(error, "object " + std::to_string(index) + " is not in the table");
    const std::uint64_t offset = Integer(table_ + index * offsetSize_, offsetSize_);
    if (offset >= file_.size()) return Fail(error, "object " + std::to_string(index) + " is past the file");
    *at = static_cast<std::size_t>(offset);
    return true;
}

//@own: the count of a marker whose low nibble is the length, or 0xF and an integer object after it; `*at` moves to the content
bool PropertyList::Length(std::size_t* at, std::uint64_t* n, std::string* error) const {
    const std::uint8_t nibble = file_[*at] & 0x0F;
    ++*at;
    if (nibble != 0x0F) {
        *n = nibble;
        return true;
    }
    if (*at >= file_.size() || (file_[*at] & 0xF0) != 0x10) return Fail(error, "a length is not an integer object");
    const std::size_t size = static_cast<std::size_t>(1) << (file_[*at] & 0x0F);
    if (size > 8 || *at + 1 + size > file_.size()) return Fail(error, "a length integer runs past the file");
    *n = Integer(*at + 1, size);
    *at += 1 + size;
    return true;
}

//@own: every key and value of the dictionary read as a string
bool StringDictionary(const PropertyList& list, std::uint64_t index, std::map<std::string, std::string>* table, std::string* error) {
    std::vector<std::pair<std::uint64_t, std::uint64_t>> entries;
    if (!list.Dictionary(index, &entries, error)) return false;
    table->clear();
    for (const auto& [k, v] : entries) {
        std::string key, value;
        if (!list.Text(k, &key, error) || !list.Text(v, &value, error)) return false;
        (*table)[key] = value;
    }
    return true;
}

//@own: the entry of a dictionary value
const Value* Value::Find(std::string_view key) const {
    if (kind != Kind::Dictionary) return nullptr;
    const auto it = entries.find(key);
    return it == entries.end() ? nullptr : &it->second;
}

//@own: an object of the bplist00 layout by its marker: 0x0 booleans, 0x1 integers, 0x2 reals, 0x5 and 0x6 strings, 0xA arrays, 0xD dictionaries
bool ReadValue(const PropertyList& list, std::uint64_t index, Value* value, std::string* error) {
    return list.Read(index, value, error, 0);
}

//@own: see ReadValue; `depth` bounds a list that refers to itself
bool PropertyList::Read(std::uint64_t index, Value* value, std::string* error, int depth) const {
    if (depth > 64) return Fail(error, "a property list nests deeper than 64");
    std::size_t at = 0;
    if (!Locate(index, &at, error)) return false;
    const std::uint8_t marker = file_[at];
    *value = Value{};
    switch (marker & 0xF0) {
    case 0x00:
        if (marker != 0x08 && marker != 0x09) return Fail(error, "object " + std::to_string(index) + " is not a value this reader knows");
        value->kind = Value::Kind::Boolean;
        value->boolean = marker == 0x09;
        return true;
    case 0x10: {
        const std::size_t size = std::size_t(1) << (marker & 0x0F);
        // One of sixteen bytes is a 64-bit number without a sign: its last eight hold it.
        if (size > 16 || at + 1 + size > file_.size()) return Fail(error, "an integer runs past the file");
        value->kind = Value::Kind::Integer;
        value->integer = static_cast<std::int64_t>((size == 16 ? Integer(at + 9, 8) : Integer(at + 1, size)));
        return true;
    }
    case 0x20: {
        const std::size_t size = std::size_t(1) << (marker & 0x0F);
        if ((size != 4 && size != 8) || at + 1 + size > file_.size()) return Fail(error, "a real is not 4 or 8 bytes");
        value->kind = Value::Kind::Real;
        const std::uint64_t bits = Integer(at + 1, size);
        value->real = size == 4 ? double(std::bit_cast<float>(static_cast<std::uint32_t>(bits))) : std::bit_cast<double>(bits);
        return true;
    }
    case 0x40: {
        std::uint64_t n = 0;
        if (!Length(&at, &n, error)) return false;
        if (at + n > file_.size()) return Fail(error, "data runs past the file");
        value->kind = Value::Kind::Data;
        value->text.assign(reinterpret_cast<const char*>(file_.data() + at), static_cast<std::size_t>(n));
        return true;
    }
    case 0x80: {
        const std::size_t size = std::size_t(1) + (marker & 0x0F);
        if (size > 8 || at + 1 + size > file_.size()) return Fail(error, "a UID runs past the file");
        value->kind = Value::Kind::Uid;
        value->integer = static_cast<std::int64_t>(Integer(at + 1, size));
        return true;
    }
    case 0x50:
    case 0x60:
        value->kind = Value::Kind::String;
        return Text(index, &value->text, error);
    case 0xA0: {
        std::uint64_t n = 0;
        if (!Length(&at, &n, error)) return false;
        if (at + n * refSize_ > file_.size()) return Fail(error, "an array runs past the file");
        value->kind = Value::Kind::Array;
        value->items.resize(n);
        for (std::uint64_t i = 0; i < n; ++i)
            if (!Read(Integer(at + i * refSize_, refSize_), &value->items[i], error, depth + 1)) return false;
        return true;
    }
    case 0xD0: {
        std::vector<std::pair<std::uint64_t, std::uint64_t>> pairs;
        if (!Dictionary(index, &pairs, error)) return false;
        value->kind = Value::Kind::Dictionary;
        for (const auto& [k, v] : pairs) {
            std::string key;
            if (!Text(k, &key, error)) return false;
            Value item;
            if (!Read(v, &item, error, depth + 1)) return false;
            value->entries.emplace(std::move(key), std::move(item));
        }
        return true;
    }
    default:
        return Fail(error, "object " + std::to_string(index) + " is not a value this reader knows");
    }
}

namespace {

// The XML property list's text, read element by element.
struct XmlReader {
    std::string_view text;
    std::size_t at = 0;
    std::string* error = nullptr;

    //@own: past spaces, comments, the XML declaration and the doctype
    void SkipMisc() {
        for (;;) {
            while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n')) ++at;
            if (text.substr(at, 4) == "<!--") {
                const std::size_t end = text.find("-->", at);
                at = end == std::string_view::npos ? text.size() : end + 3;
            } else if (text.substr(at, 2) == "<?" || text.substr(at, 2) == "<!") {
                const std::size_t end = text.find('>', at);
                at = end == std::string_view::npos ? text.size() : end + 1;
            } else {
                return;
            }
        }
    }

    //@own: the next tag's name and whether it is a closing or an empty one; `at` moves past it
    bool Tag(std::string* name, bool* closing, bool* empty) {
        SkipMisc();
        if (at >= text.size() || text[at] != '<') return Fail(error, "an XML property list lacks a tag at " + std::to_string(at));
        const std::size_t end = text.find('>', at);
        if (end == std::string_view::npos) return Fail(error, "an XML tag is not closed");
        std::string_view inside = text.substr(at + 1, end - at - 1);
        at = end + 1;
        *closing = !inside.empty() && inside.front() == '/';
        if (*closing) inside.remove_prefix(1);
        *empty = !inside.empty() && inside.back() == '/';
        if (*empty) inside.remove_suffix(1);
        const std::size_t space = inside.find_first_of(" \t\r\n");
        *name = std::string(inside.substr(0, space));
        return true;
    }

    //@own: the character data up to `</name>`, its five entities and numeric references decoded
    bool Content(const std::string& name, std::string* out) {
        const std::string close = "</" + name + ">";
        const std::size_t end = text.find(close, at);
        if (end == std::string_view::npos) return Fail(error, "<" + name + "> is not closed");
        out->clear();
        for (std::size_t i = at; i < end; ++i) {
            if (text[i] != '&') {
                *out += text[i];
                continue;
            }
            const std::size_t semicolon = text.find(';', i);
            if (semicolon == std::string_view::npos || semicolon > end) return Fail(error, "an XML entity is not closed");
            const std::string_view entity = text.substr(i + 1, semicolon - i - 1);
            if (entity == "amp") *out += '&';
            else if (entity == "lt") *out += '<';
            else if (entity == "gt") *out += '>';
            else if (entity == "quot") *out += '"';
            else if (entity == "apos") *out += '\'';
            else if (!entity.empty() && entity.front() == '#') {
                const bool hex = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X');
                std::uint32_t code = 0;
                const std::string_view digits = entity.substr(hex ? 2 : 1);
                if (std::from_chars(digits.data(), digits.data() + digits.size(), code, hex ? 16 : 10).ec != std::errc{})
                    return Fail(error, "an XML character reference is not a number");
                Append(*out, code);
            } else {
                return Fail(error, "an XML entity this reader does not know: " + std::string(entity));
            }
            i = semicolon;
        }
        at = end + close.size();
        return true;
    }

    //@own: the bytes of a <data> element's base64, its line breaks and indents passed over
    bool Decode(std::string_view content, std::string* bytes) {
        std::uint32_t chunk = 0;
        int bits = 0;
        bool ended = false;
        for (const char c : content) {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
            if (c == '=') {
                ended = true;
                continue;
            }
            const int six = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
            if (six < 0 || ended) return Fail(error, "a <data> element is not base64");
            chunk = (chunk << 6) | static_cast<std::uint32_t>(six), bits += 6;
            if (bits >= 8) bits -= 8, *bytes += static_cast<char>((chunk >> bits) & 0xFF);
        }
        return bits < 6 || Fail(error, "a <data> element's base64 is cut short");
    }

    //@own: one value element and everything under it
    bool ValueAt(Value* value, int depth) {
        if (depth > 64) return Fail(error, "an XML property list nests deeper than 64");
        std::string name;
        bool closing = false, empty = false;
        if (!Tag(&name, &closing, &empty)) return false;
        if (closing) return Fail(error, "</" + name + "> where a value was expected");
        *value = Value{};
        if (name == "true" || name == "false") {
            value->kind = Value::Kind::Boolean;
            value->boolean = name == "true";
            if (!empty) {
                if (!Tag(&name, &closing, &empty) || !closing) return Fail(error, "a boolean element is not closed");
            }
            return true;
        }
        if (name == "string" || name == "integer" || name == "real") {
            std::string content;
            if (!empty && !Content(name, &content)) return false;
            if (name == "string") {
                value->kind = Value::Kind::String;
                value->text = std::move(content);
            } else if (name == "integer") {
                value->kind = Value::Kind::Integer;
                value->integer = std::strtoll(content.c_str(), nullptr, 10);
            } else {
                value->kind = Value::Kind::Real;
                value->real = std::strtod(content.c_str(), nullptr);
            }
            return true;
        }
        if (name == "data") {
            std::string content;
            if (!empty && !Content(name, &content)) return false;
            value->kind = Value::Kind::Data;
            return Decode(content, &value->text);
        }
        if (name == "array" || name == "dict") {
            const bool dictionary = name == "dict";
            value->kind = dictionary ? Value::Kind::Dictionary : Value::Kind::Array;
            if (empty) return true;
            for (;;) {
                SkipMisc();
                if (text.substr(at, 2) == "</") {
                    if (!Tag(&name, &closing, &empty)) return false;
                    return true;
                }
                std::string key;
                if (dictionary) {
                    if (!Tag(&name, &closing, &empty) || name != "key" || closing) return Fail(error, "a dictionary entry lacks its <key>");
                    if (!empty && !Content("key", &key)) return false;
                }
                Value item;
                if (!ValueAt(&item, depth + 1)) return false;
                if (dictionary) value->entries.emplace(std::move(key), std::move(item));
                else value->items.push_back(std::move(item));
            }
        }
        return Fail(error, "<" + name + "> is a property list element this reader does not take");
    }
};

} // namespace

//@own: the XML form of a property list: <plist> around one value
bool ParseXmlPropertyList(std::string_view text, Value* value, std::string* error) {
    XmlReader reader{text, 0, error};
    std::string name;
    bool closing = false, empty = false;
    if (!reader.Tag(&name, &closing, &empty) || name != "plist" || closing) return Fail(error, "not an XML property list");
    return reader.ValueAt(value, 0);
}

//@own: the binary form when the file starts with bplist00, else the XML form
bool ReadPropertyList(std::span<const std::uint8_t> file, Value* value, std::string* error) {
    if (file.size() >= 8 && std::memcmp(file.data(), "bplist00", 8) == 0) {
        const PropertyList list(file);
        if (!list.Valid()) return Fail(error, "a binary property list's trailer is not valid");
        return ReadValue(list, list.Top(), value, error);
    }
    return ParseXmlPropertyList(std::string_view(reinterpret_cast<const char*>(file.data()), file.size()), value, error);
}

namespace {

//@own: text with XML's five reserved characters escaped
std::string Escaped(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default: out += c;
        }
    }
    return out;
}

//@own: one value and everything under it, a tab of indent per level, as CFPropertyList's XML writer lays them
void WriteXml(const Value& value, int depth, std::string& out) {
    const std::string indent(static_cast<std::size_t>(depth), '\t');
    switch (value.kind) {
    case Value::Kind::String: out += indent + "<string>" + Escaped(value.text) + "</string>\n"; break;
    case Value::Kind::Integer: out += indent + "<integer>" + std::to_string(value.integer) + "</integer>\n"; break;
    case Value::Kind::Real: {
        // The shortest text that reads back as the same double.
        char text[32];
        const auto end = std::to_chars(text, text + sizeof text, value.real);
        out += indent + "<real>" + std::string(text, end.ptr) + "</real>\n";
        break;
    }
    case Value::Kind::Boolean: out += indent + (value.boolean ? "<true/>\n" : "<false/>\n"); break;
    case Value::Kind::Array:
        if (value.items.empty()) { out += indent + "<array/>\n"; break; }
        out += indent + "<array>\n";
        for (const Value& item : value.items) WriteXml(item, depth + 1, out);
        out += indent + "</array>\n";
        break;
    case Value::Kind::Dictionary:
        if (value.entries.empty()) { out += indent + "<dict/>\n"; break; }
        out += indent + "<dict>\n";
        for (const auto& [key, item] : value.entries) {
            out += indent + "\t<key>" + Escaped(key) + "</key>\n";
            WriteXml(item, depth + 1, out);
        }
        out += indent + "</dict>\n";
        break;
    case Value::Kind::Data: {
        static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string encoded;
        const auto& bytes = value.text;
        for (std::size_t i = 0; i < bytes.size(); i += 3) {
            const std::uint32_t chunk = (std::uint32_t(std::uint8_t(bytes[i])) << 16) |
                                        (i + 1 < bytes.size() ? std::uint32_t(std::uint8_t(bytes[i + 1])) << 8 : 0u) |
                                        (i + 2 < bytes.size() ? std::uint32_t(std::uint8_t(bytes[i + 2])) : 0u);
            encoded += kAlphabet[(chunk >> 18) & 63], encoded += kAlphabet[(chunk >> 12) & 63];
            encoded += i + 1 < bytes.size() ? kAlphabet[(chunk >> 6) & 63] : '=';
            encoded += i + 2 < bytes.size() ? kAlphabet[chunk & 63] : '=';
        }
        out += indent + "<data>" + encoded + "</data>\n";
        break;
    }
    case Value::Kind::Uid:
        // The XML form of a UID, as CFPropertyList writes one: a dictionary of CF$UID.
        out += indent + "<dict>\n" + indent + "\t<key>CF$UID</key>\n" + indent + "\t<integer>" + std::to_string(value.integer) + "</integer>\n" + indent + "</dict>\n";
        break;
    }
}

} // namespace

//@own: the XML form of a property list, with the header and doctype Apple's writer puts before <plist version="1.0">
std::string WriteXmlPropertyList(const Value& value) {
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                      "<plist version=\"1.0\">\n";
    WriteXml(value, 0, out);
    out += "</plist>\n";
    return out;
}

} // namespace Glassier::Asset
