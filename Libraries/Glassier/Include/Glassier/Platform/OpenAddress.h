#pragma once

#include <string>

namespace Glassier::Platform {

// An http or https address shown in the person's browser; nothing else is opened. The error does not repeat the address, which may hold a key.
bool OpenAddress(const std::string& address, std::string* error);

} // namespace Glassier::Platform
