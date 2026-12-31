#pragma once

namespace Glassier {

struct Version {
    int major, minor, patch;
};

Version GetVersion();
const char* AppleBuild();

} // namespace Glassier
