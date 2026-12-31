#pragma once

#include <string>
#include <string_view>
#include <vector>

// Files as the programs of a Linux desktop hand them to each other: text/uri-list (RFC 2483), a line for each file: URI (RFC 8089).
namespace Glassier::Platform {

// The path a file: URI names, UTF-8; empty for any other.
std::string PathOfUri(std::string_view uri);
// A list of the paths, and the paths of a list, which comments and what is no file are left out of.
std::string UriListOf(const std::vector<std::string>& paths);
std::vector<std::string> PathsOfUriList(std::string_view list);

} // namespace Glassier::Platform
