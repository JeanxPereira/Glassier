#pragma once

#include <Glassier/Asset/PropertyList.h>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The user's defaults by domain, as CFPreferences keeps them on macOS in ~/Library/Preferences/<domain>.plist: the global domain
// (kCFPreferencesAnyApplication, `.GlobalPreferences`) every program reads, and a program's own; here `<domain>.plist` in
// $GLASSIER_PREFERENCES, else %APPDATA%\Glassier\Preferences.
//
// A write is a read-modify-write under a lock the user's processes share, the file replaced whole (a new file written and flushed,
// then moved over the old one), so a reader never sees half a file and two writers never lose each other's keys. Every process
// that watches hears of a change to any domain, its own or another's (the folder is watched), as macOS's processes hear cfprefsd.
namespace Glassier::Platform::Preferences {

inline constexpr std::string_view kGlobalDomain = ".GlobalPreferences";

// A domain's file.
std::filesystem::path DomainFile(std::string_view domain);

// The value of `key` in `domain` as the file holds it now; none when the key or the file is absent or unreadable.
std::optional<Asset::Value> CopyValue(std::string_view domain, std::string_view key);

// Keys of `domain` set to their values, or removed where the value is none, in one write; false and *error when the file cannot be written, or
// is there and cannot be opened. A file that is not a property list is kept as `<domain>.plist.damaged` and a new one begun.
bool SetValues(std::string_view domain, const std::vector<std::pair<std::string, std::optional<Asset::Value>>>& values, std::string* error);

//@own: one key set or removed
inline bool SetValue(std::string_view domain, std::string_view key, const std::optional<Asset::Value>& value, std::string* error) {
    return SetValues(domain, {{std::string(key), value}}, error);
}

// `changed` called on a thread of the store's after a domain's file changes, until Unwatch with the result.
std::size_t Watch(std::function<void()> changed);
void Unwatch(std::size_t id);

} // namespace Glassier::Platform::Preferences
