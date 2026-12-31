#pragma once

// The languages and the formatting locale the system is set to (Windows/Locale.cpp, Linux/Locale.cpp).
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Platform {

// Best first; empty when the system names none.
std::vector<std::string> SystemLanguages();
// An identifier ICU takes; empty when there is none.
std::string SystemLocale();

// Whether the system is set to a twelve-hour clock, whatever its locale; nothing when it says nothing of its own.
std::optional<bool> SystemTwelveHourClock();

} // namespace Glassier::Platform
