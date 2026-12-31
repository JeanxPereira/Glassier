#include <Glassier/Asset/StringCatalog.h>

#include <Glassier/Asset/Json.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>
#include <utility>

namespace Glassier::Asset {

namespace {

// A conversion of a format: where it is in the text, the argument it takes from 0 and its kind.
struct Conversion {
    std::size_t start = 0, end = 0;
    std::size_t argument = 0;
    char kind = '@';
    std::string rest;       // what follows the position: "lld", ".1f"
    std::string variable;   // of %#@name@
};

using Error = std::string;

//@own: a string value
Value Text(std::string text) {
    Value value;
    value.text = std::move(text);
    return value;
}

//@own: a dictionary's entry when it is one itself
const Value* Under(const Value* value, std::string_view key) {
    const Value* const found = value != nullptr ? value->Find(key) : nullptr;
    return found != nullptr && found->kind == Value::Kind::Dictionary ? found : nullptr;
}

// The conversions of a format as Format reads them (Bundle.cpp). `arg` is the argument a substitution's %arg stands for.
//@own: see the comment
std::vector<Conversion> Conversions(std::string_view text, std::optional<std::size_t> arg, const std::string& argSpecifier, Error* error) {
    std::vector<Conversion> found;
    std::size_t next = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') continue;
        Conversion made;
        made.start = i++;
        if (i < text.size() && text[i] == '%') continue;
        if (arg && text.substr(i).starts_with("arg")) {
            made.end = i + 3, made.argument = *arg, made.rest = argSpecifier, made.kind = argSpecifier.find_first_of("fFeEgG") != std::string::npos ? 'f' : 'i';
            found.push_back(made), i += 2;
            continue;
        }
        std::size_t digits = i;
        while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') ++digits;
        std::optional<std::size_t> position;
        if (digits > i && digits - i < 4 && digits < text.size() && text[digits] == '$') position = std::stoul(std::string(text.substr(i, digits - i))), i = digits + 1;
        if (position == 0) return *error = "its arguments are counted from 1", found;
        if (text.substr(i).starts_with("#@")) {
            const std::size_t close = text.find('@', i + 2);
            if (close == std::string_view::npos) return *error = "a %#@ is not closed", found;
            made.variable = std::string(text.substr(i + 2, close - i - 2)), made.end = close + 1;
            found.push_back(made), i = close;
            continue;
        }
        const std::size_t rest = i;
        while (i < text.size() && std::string_view("-+ #0123456789.hlqzjtL").find(text[i]) != std::string_view::npos) ++i;
        const char conversion = i < text.size() ? text[i] : '\0';
        if (conversion == '@') made.kind = '@';
        else if (conversion != '\0' && std::string_view("diuxXo").find(conversion) != std::string_view::npos) made.kind = 'i';
        else if (conversion != '\0' && std::string_view("fFeEgGaA").find(conversion) != std::string_view::npos) made.kind = 'f';
        else return *error = "a % that is no conversion: a percent sign is written %%", found;
        made.rest = std::string(text.substr(rest, i + 1 - rest)), made.end = i + 1;
        made.argument = position ? *position - 1 : next++;
        found.push_back(made);
    }
    return found;
}

// What a text takes, by argument.
using Signature = std::map<std::size_t, char>;

// One language's string on its way to the loctable's form.
struct Entry {
    Value value;
    Signature takes;
};

//@own: the conversions noted in the signature; false when one argument is of two kinds
bool Note(const std::vector<Conversion>& conversions, Signature* takes) {
    for (const Conversion& each : conversions)
        if (each.variable.empty())
            if (const auto [at, made] = takes->emplace(each.argument, each.kind); !made && at->second != each.kind) return false;
    return true;
}

// Every argument by its position, so that a plural's text takes the same ones wherever its number is; `variables` are the positions of the
// plural variables.
//@own: see the comment
std::string Positional(std::string_view text, const std::vector<Conversion>& conversions, const std::map<std::string, std::size_t>& variables) {
    std::string out;
    std::size_t at = 0;
    for (const Conversion& each : conversions) {
        out += text.substr(at, each.start - at), at = each.end;
        if (each.variable.empty()) out += "%" + std::to_string(each.argument + 1) + "$" + each.rest;
        else out += "%" + std::to_string(variables.at(each.variable) + 1) + "$#@" + each.variable + "@";
    }
    out += text.substr(at);
    return out;
}

//@own: a stringUnit's value once it is translated
const std::string* UnitOf(const Value* of) {
    const Value* const unit = Under(of, "stringUnit");
    if (unit == nullptr) return nullptr;
    if (const Value* const state = unit->Find("state"); state != nullptr && state->text == "new") return nullptr;
    const Value* const value = unit->Find("value");
    return value != nullptr && value->kind == Value::Kind::String ? &value->text : nullptr;
}

// The plural variable of a dictionary of categories, its texts over `argument`.
//@own: see the comment
std::optional<Value> Plural(const Value& categories, std::optional<std::size_t> argument, std::string specifier, bool substitution, Signature* takes, std::size_t* counted, Error* error) {
    std::map<std::string, std::pair<const std::string*, std::vector<Conversion>>> texts;
    for (const auto& [category, of] : categories.entries) {
        if (std::string_view("zero one two few many other").find(category) == std::string_view::npos) return *error = "'" + category + "' is no plural category", std::nullopt;
        const std::string* const text = UnitOf(&of);
        if (text == nullptr) continue;
        std::vector<Conversion> conversions = Conversions(*text, substitution ? argument : std::nullopt, specifier, error);
        if (!error->empty()) return std::nullopt;
        for (const Conversion& each : conversions)
            if (!each.variable.empty()) return *error = "a plural holds another", std::nullopt;
        if (!Note(conversions, takes)) return *error = "an argument is of two kinds", std::nullopt;
        texts[category] = {text, std::move(conversions)};
    }
    if (texts.empty()) return std::nullopt;
    if (!texts.contains("other")) return *error = "a plural has no 'other'", std::nullopt;
    if (!argument) {
        // The number it goes by: the only one its texts take.
        for (const auto& [index, kind] : *takes) {
            if (kind == '@') continue;
            if (argument) return *error = "a plural over more than one number is written with substitutions", std::nullopt;
            argument = index;
        }
        if (!argument) return *error = "a plural takes no number", std::nullopt;
        for (const auto& [category, text] : texts)
            for (const Conversion& each : text.second)
                if (each.argument == *argument) specifier = each.rest;
    }
    Value variable;
    variable.kind = Value::Kind::Dictionary;
    variable.entries["NSStringFormatSpecTypeKey"] = Text("NSStringPluralRuleType");
    variable.entries["NSStringFormatValueTypeKey"] = Text(specifier);
    for (const auto& [category, text] : texts) variable.entries[category] = Text(Positional(*text.first, text.second, {}));
    *counted = *argument;
    return variable;
}

// A language's string: a text, a plural, or a text with substitutions; nothing when it has none, or with *error.
//@own: see the comment
std::optional<Entry> Localization(const Value* of, const std::string& language, Error* error) {
    Entry entry;
    entry.value.kind = Value::Kind::Dictionary;
    if (const Value* const device = Under(Under(of, "variations"), "device")) {
        const Value* const mac = Under(device, "mac");
        return Localization(mac != nullptr ? mac : Under(device, "other"), language, error);
    }
    if (const Value* const plural = Under(Under(of, "variations"), "plural")) {
        std::size_t argument = 0;
        std::optional<Value> variable = Plural(*plural, std::nullopt, {}, false, &entry.takes, &argument, error);
        if (!variable) return std::nullopt;
        entry.value.entries["NSStringLocalizedFormatKey"] = Text("%" + std::to_string(argument + 1) + "$#@value@");
        entry.value.entries["value"] = std::move(*variable);
        entry.value.entries["NSStringFormatLocaleKey"] = Text(language);
        return entry;
    }
    const std::string* const text = UnitOf(of);
    if (text == nullptr) return std::nullopt;
    const std::vector<Conversion> conversions = Conversions(*text, std::nullopt, {}, error);
    if (!error->empty()) return std::nullopt;
    if (!Note(conversions, &entry.takes)) return *error = "an argument is of two kinds", std::nullopt;
    const Value* const substitutions = Under(of, "substitutions");
    std::map<std::string, std::size_t> variables;
    for (const Conversion& each : conversions) {
        if (each.variable.empty() || variables.contains(each.variable)) continue;
        const Value* const substitution = Under(substitutions, each.variable);
        const Value* const plural = Under(Under(substitution, "variations"), "plural");
        if (plural == nullptr) return *error = "%#@" + each.variable + "@ has no plural among the substitutions", std::nullopt;
        const Value* const number = substitution->Find("argNum");
        const Value* const specifier = substitution->Find("formatSpecifier");
        std::size_t argument = number != nullptr && number->real >= 1.0 && number->real < 100.0 ? static_cast<std::size_t>(number->real) - 1 : variables.size();
        const std::string written = specifier != nullptr && !specifier->text.empty() ? specifier->text : "lld";
        const char kind = written.find_first_of("fFeEgG") != std::string::npos ? 'f' : 'i';
        if (const auto [at, made] = entry.takes.emplace(argument, kind); !made && at->second != kind) return *error = "an argument is of two kinds", std::nullopt;
        std::optional<Value> variable = Plural(*plural, argument, written, true, &entry.takes, &argument, error);
        if (!variable) return error->empty() ? (*error = "%#@" + each.variable + "@ has no text") : *error, std::nullopt;
        variables[each.variable] = argument, entry.value.entries[each.variable] = std::move(*variable);
    }
    if (variables.empty()) return entry.value = Text(*text), entry;
    entry.value.entries["NSStringLocalizedFormatKey"] = Text(Positional(*text, conversions, variables));
    entry.value.entries["NSStringFormatLocaleKey"] = Text(language);
    return entry;
}

//@own: the catalog's object and its strings
bool Read(std::string_view json, Value* catalog, const Value** strings, std::string* error) {
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3);
    if (!ParseJson(json, catalog, error)) return false;
    *strings = Under(catalog, "strings");
    const Value* const source = catalog->Find("sourceLanguage");
    if (*strings != nullptr && source != nullptr && source->kind == Value::Kind::String && !source->text.empty()) return true;
    return *error = "not a String Catalog: it has no sourceLanguage or no strings", false;
}

//@own: a JSON string
void WriteJsonText(std::string_view text, std::string& out) {
    out += '"';
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c == '\r') out += "\\r";
        else if (static_cast<unsigned char>(c) < 0x20) {
            char code[8];
            std::snprintf(code, sizeof code, "\\u%04x", static_cast<unsigned>(c));
            out += code;
        } else out += c;
    }
    out += '"';
}

//@own: JSON two spaces in, the keys by name
void WriteJson(const Value& value, std::size_t depth, std::string& out) {
    const std::string inner(2 * depth + 2, ' '), outer(2 * depth, ' ');
    switch (value.kind) {
    case Value::Kind::Dictionary: {
        out += "{";
        bool first = true;
        for (const auto& [key, item] : value.entries) {
            out += first ? "\n" + inner : ",\n" + inner;
            first = false;
            WriteJsonText(key, out);
            out += " : ";
            WriteJson(item, depth + 1, out);
        }
        out += (first ? "\n\n" : "\n") + outer + "}";
        break;
    }
    case Value::Kind::Array:
        out += "[";
        for (std::size_t i = 0; i < value.items.size(); ++i) out += (i == 0 ? "\n" : ",\n") + inner, WriteJson(value.items[i], depth + 1, out);
        out += "\n" + outer + "]";
        break;
    case Value::Kind::Boolean: out += value.boolean ? "true" : "false"; break;
    case Value::Kind::Integer: out += std::to_string(value.integer); break;
    case Value::Kind::Real: {
        char number[32];
        std::snprintf(number, sizeof number, "%.15g", value.real);
        out += number;
        break;
    }
    default: WriteJsonText(value.text, out); break;
    }
}

} // namespace

//@own: see the header; xcstringstool has not been read, the form it writes is the loctable's (LocalizedStrings26B131.md)
std::optional<CompiledStrings> CompileStringCatalog(std::string_view json, std::string* error) {
    Value catalog;
    const Value* strings = nullptr;
    if (!Read(json, &catalog, &strings, error)) return std::nullopt;
    CompiledStrings made;
    made.sourceLanguage = catalog.Find("sourceLanguage")->text;
    std::set<std::string> languages{made.sourceLanguage};
    for (const auto& [key, of] : strings->entries)
        if (const Value* const localizations = Under(&of, "localizations"))
            for (const auto& [language, unused] : localizations->entries) languages.insert(language);
    made.languages.assign(languages.begin(), languages.end());

    made.loctable.kind = Value::Kind::Dictionary;
    std::map<std::string, Value*> tables;
    for (const std::string& language : made.languages) {
        Value& table = made.loctable.entries[language];
        table.kind = Value::Kind::Dictionary, tables[language] = &table;
    }
    std::map<std::string, std::vector<std::string>> missing;
    for (const auto& [key, of] : strings->entries) {
        if (key.empty()) continue;
        const auto fail = [&](const std::string& language, const std::string& why) { return *error = "'" + key + "' in " + language + ": " + why, std::nullopt; };
        const Value* const localizations = Under(&of, "localizations");
        const auto in = [&](const std::string& language) { return localizations != nullptr ? localizations->Find(language) : nullptr; };
        Error why;
        std::optional<Entry> source = Localization(in(made.sourceLanguage), made.sourceLanguage, &why);
        if (!why.empty()) return fail(made.sourceLanguage, why);
        if (!source) {
            // The key is the source's text.
            source = Entry{Text(key), {}};
            const std::vector<Conversion> conversions = Conversions(key, std::nullopt, {}, &why);
            if (why.empty() && !Note(conversions, &source->takes)) why = "an argument is of two kinds";
            if (!why.empty()) return fail(made.sourceLanguage, why);
        }
        std::string letters;
        for (const auto& [index, kind] : source->takes) {
            if (index != letters.size()) return fail(made.sourceLanguage, "argument " + std::to_string(letters.size() + 1) + " is not used");
            letters += kind;
        }
        made.arguments[key] = letters;
        const Value* const translated = of.Find("shouldTranslate");
        const bool wanted = translated == nullptr || translated->kind != Value::Kind::Boolean || translated->boolean;
        for (const std::string& language : made.languages) {
            std::optional<Entry> entry = language == made.sourceLanguage ? source : Localization(in(language), language, &why);
            if (!why.empty()) return fail(language, why);
            if (!entry) {
                if (wanted) missing[language].push_back(key);
                tables[language]->entries[key] = source->value;
                continue;
            }
            for (const auto& [index, kind] : entry->takes)
                if (index >= letters.size() || letters[index] != kind) return fail(language, "argument " + std::to_string(index + 1) + " is not the source's");
            if (entry->takes.size() < letters.size()) made.warnings.push_back("'" + key + "' in " + language + " leaves out an argument");
            tables[language]->entries[key] = std::move(entry->value);
        }
    }
    for (const auto& [language, keys] : missing) {
        std::string names;
        for (std::size_t i = 0; i < std::min<std::size_t>(keys.size(), 5); ++i) names += (i == 0 ? "'" : ", '") + keys[i] + "'";
        if (keys.size() > 5) names += " and " + std::to_string(keys.size() - 5) + " more";
        made.warnings.push_back("not translated to " + language + ": " + names);
    }
    return made;
}

//@own: a scan of the literals, past comments, raw strings and characters
std::vector<std::string> LocalizedKeys(std::string_view source) {
    std::vector<std::string> keys;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const std::string_view rest = source.substr(i);
        const bool word = i > 0 && (std::isalnum(static_cast<unsigned char>(source[i - 1])) != 0 || source[i - 1] == '_');
        std::size_t end = std::string_view::npos;
        if (rest.starts_with("//")) end = source.find('\n', i);
        else if (rest.starts_with("/*")) end = source.find("*/", i + 2), end = end == std::string_view::npos ? end : end + 1;
        else if (rest.starts_with("R\"") && !word) {
            const std::size_t open = source.find('(', i);
            if (open == std::string_view::npos) break;
            const std::string close = ")" + std::string(source.substr(i + 2, open - i - 2)) + "\"";
            end = source.find(close, open), end = end == std::string_view::npos ? end : end + close.size() - 1;
        } else if (source[i] == '\'' && !word) {   // not a figure's separator
            for (end = i + 1; end < source.size() && source[end] != '\''; ++end)
                if (source[end] == '\\') ++end;
        } else if (source[i] == '"') {
            std::string text = "\"";
            for (end = i + 1; end < source.size() && source[end] != '"' && source[end] != '\n'; ++end) {
                if (source[end] == '\\' && end + 1 < source.size()) text += source[end++];
                text += source[end];
            }
            // The escapes a text has are JSON's too, but for the quote's.
            for (std::size_t at = 0; (at = text.find("\\'", at)) != std::string::npos; ++at) text.erase(at, 1);
            Value value;
            std::string ignored;
            constexpr std::string_view kSuffix = "_localized";
            if (end < source.size() && source.substr(end + 1).starts_with(kSuffix) && ParseJson(text + '"', &value, &ignored) && std::ranges::find(keys, value.text) == keys.end()) keys.push_back(value.text);
        } else continue;
        if (end >= source.size()) break;
        i = end;
    }
    return keys;
}

//@own: see the header
std::optional<std::string> AddKeys(std::string_view json, const std::vector<std::string>& keys, std::string* error) {
    Value catalog;
    const Value* strings = nullptr;
    if (!Read(json, &catalog, &strings, error)) return std::nullopt;
    bool added = false;
    for (const std::string& key : keys) {
        const auto [at, made] = catalog.entries["strings"].entries.try_emplace(key);
        if (made) at->second.kind = Value::Kind::Dictionary, added = true;
    }
    if (!added) return std::nullopt;
    std::string out;
    WriteJson(catalog, 0, out);
    return out + "\n";
}

} // namespace Glassier::Asset
