#pragma once

// The person's keyboard and pointer, asked from the system when called.
#include <optional>
#include <string>

namespace Glassier::Platform {

// The keyboard in use as the system names it, UTF-8; empty when the person has only one.
std::string InputSourceName();
// The seconds since the person last used any keyboard or pointer of the session; nothing when the system does not say.
std::optional<double> SecondsSinceInput();

} // namespace Glassier::Platform
