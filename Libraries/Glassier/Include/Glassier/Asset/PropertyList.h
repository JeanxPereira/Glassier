#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// A binary property list (bplist00) read where it lies, object by object: the dictionaries and strings Apple's
// resources hold (loctables, name_aliases.strings). An XML property list (Info.plist) is read whole into a Value.
namespace Glassier::Asset {

// One property list object: a string, an integer, a real, a boolean, an array, a dictionary, data (its bytes in `text`) or
// a keyed archive's UID (its index in `integer`); dates are refused by the readers.
struct Value {
    enum class Kind { String, Integer, Real, Boolean, Array, Dictionary, Data, Uid };
    Kind kind = Kind::String;
    std::string text;
    std::int64_t integer = 0;
    double real = 0.0;
    bool boolean = false;
    std::vector<Value> items;
    std::map<std::string, Value, std::less<>> entries;

    // The entry `key` of a dictionary; null when this is not one or has no such key.
    const Value* Find(std::string_view key) const;
};

class PropertyList {
public:
    // Over the whole file; Valid says whether its header and trailer are a bplist00's.
    explicit PropertyList(std::span<const std::uint8_t> file);

    bool Valid() const { return valid_; }
    // The top object's index.
    std::uint64_t Top() const { return top_; }
    // The dictionary at object `index`: its keys' and values' object indices, in the file's order.
    bool Dictionary(std::uint64_t index, std::vector<std::pair<std::uint64_t, std::uint64_t>>* entries, std::string* error) const;
    // The string at object `index` as UTF-8 (ASCII or UTF-16BE).
    bool Text(std::uint64_t index, std::string* out, std::string* error) const;

private:
    friend bool ReadValue(const PropertyList& list, std::uint64_t index, Value* value, std::string* error);
    bool Read(std::uint64_t index, Value* value, std::string* error, int depth) const;
    std::uint64_t Integer(std::size_t at, std::size_t size) const;
    bool Locate(std::uint64_t index, std::size_t* at, std::string* error) const;
    bool Length(std::size_t* at, std::uint64_t* n, std::string* error) const;

    std::span<const std::uint8_t> file_;
    bool valid_ = false;
    std::size_t offsetSize_ = 0, refSize_ = 0;
    std::uint64_t count_ = 0, top_ = 0, table_ = 0;
};

// Object `index` and everything under it.
bool ReadValue(const PropertyList& list, std::uint64_t index, Value* value, std::string* error);
// An XML property list (`<?xml` ... `<plist>`) read whole.
bool ParseXmlPropertyList(std::string_view text, Value* value, std::string* error);
// A value written as an XML property list file's text (what ParseXmlPropertyList reads back).
std::string WriteXmlPropertyList(const Value& value);
// A property list file of either form read whole.
bool ReadPropertyList(std::span<const std::uint8_t> file, Value* value, std::string* error);

// The dictionary at object `index` whose keys and values are all strings, as UTF-8.
bool StringDictionary(const PropertyList& list, std::uint64_t index, std::map<std::string, std::string>* table, std::string* error);

} // namespace Glassier::Asset
