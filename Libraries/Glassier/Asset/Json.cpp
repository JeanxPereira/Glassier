#include <Glassier/Asset/Json.h>

#include <charconv>
#include <cstdint>

namespace Glassier::Asset {

namespace {

struct JsonReader {
    std::string_view text;
    std::size_t at = 0;

    //@own: past the spaces
    void Skip() {
        while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\r' || text[at] == '\t')) ++at;
    }
    //@own: `c` taken when it is next
    bool Take(char c) {
        Skip();
        if (at >= text.size() || text[at] != c) return false;
        ++at;
        return true;
    }
    //@own: a word taken when it is next
    bool Word(std::string_view word) {
        if (!text.substr(at).starts_with(word)) return false;
        at += word.size();
        return true;
    }
    //@own: four hexadecimal digits
    bool Hex(std::uint32_t* code) {
        if (at + 4 > text.size()) return false;
        const auto [end, ok] = std::from_chars(text.data() + at, text.data() + at + 4, *code, 16);
        at += 4;
        return ok == std::errc {} && end == text.data() + at;
    }
    //@own: a string's text, its escapes undone, as UTF-8
    bool Text(std::string* out) {
        if (!Take('"')) return false;
        while (at < text.size()) {
            const char c = text[at++];
            if (c == '"') return true;
            if (c != '\\') {
                *out += c;
                continue;
            }
            if (at >= text.size()) return false;
            const char e = text[at++];
            if (e != 'u') {
                *out += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
                continue;
            }
            std::uint32_t code = 0, low = 0;
            if (!Hex(&code)) return false;
            if (code >= 0xD800 && code < 0xDC00 && Word("\\u") && Hex(&low)) code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
            if (code < 0x80) {
                *out += static_cast<char>(code);
            } else {
                const int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
                *out += static_cast<char>((more == 1 ? 0xC0 : more == 2 ? 0xE0 : 0xF0) | (code >> (6 * more)));
                for (int i = more - 1; i >= 0; --i) *out += static_cast<char>(0x80 | ((code >> (6 * i)) & 0x3F));
            }
        }
        return false;
    }
    //@own: any value; `null` says it was one
    bool Read(Value* value, bool* null, int depth) {
        *value = Value {}, *null = false;
        Skip();
        if (depth > 64 || at >= text.size()) return false;
        const char c = text[at];
        if (c == '"') return Text(&value->text);
        if (c == '{' || c == '[') {
            ++at;
            const bool object = c == '{';
            const char close = object ? '}' : ']';
            value->kind = object ? Value::Kind::Dictionary : Value::Kind::Array;
            if (Take(close)) return true;
            do {
                std::string key;
                if (object && (!Text(&key) || !Take(':'))) return false;
                Value item;
                bool none = false;
                if (!Read(&item, &none, depth + 1)) return false;
                if (object && !none) value->entries.insert_or_assign(std::move(key), std::move(item));
                if (!object) value->items.push_back(std::move(item));
            } while (Take(','));
            return Take(close);
        }
        if (Word("null")) return *null = true;
        if (Word("true")) return value->kind = Value::Kind::Boolean, value->boolean = true;
        if (Word("false")) return value->kind = Value::Kind::Boolean, true;
        value->kind = Value::Kind::Real;
        const auto [end, ok] = std::from_chars(text.data() + at, text.data() + text.size(), value->real);
        at = static_cast<std::size_t>(end - text.data());
        return ok == std::errc {};
    }
};

} // namespace

//@own: RFC 8259
bool ParseJson(std::string_view text, Value* value, std::string* error) {
    JsonReader reader {text};
    bool null = false;
    const bool read = reader.Read(value, &null, 0);
    reader.Skip();
    if (read && reader.at == text.size()) return true;
    if (error != nullptr) *error = "ParseJson: not JSON at byte " + std::to_string(reader.at);
    return false;
}

} // namespace Glassier::Asset
