#include "Platform/UriList.h"

namespace Glassier::Platform {

//@own: the escapes read, the host's name left out
std::string PathOfUri(std::string_view uri) {
    constexpr std::string_view scheme = "file://";
    if (!uri.starts_with(scheme)) return {};
    uri.remove_prefix(scheme.size());
    const std::size_t root = uri.find('/');
    if (root == std::string_view::npos) return {};
    uri.remove_prefix(root);
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    std::string path;
    for (std::size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size() && digit(uri[i + 1]) >= 0 && digit(uri[i + 2]) >= 0) path += static_cast<char>(16 * digit(uri[i + 1]) + digit(uri[i + 2])), i += 2;
        else path += uri[i];
    }
    return path;
}

//@own: every byte that is not unreserved is escaped
std::string UriListOf(const std::vector<std::string>& paths) {
    constexpr std::string_view plain = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/", digits = "0123456789ABCDEF";
    std::string list;
    for (const std::string& path : paths) {
        list += "file://";
        for (const char c : path) {
            const auto byte = static_cast<unsigned char>(c);
            if (plain.find(c) != std::string_view::npos) list += c;
            else list += '%', list += digits[byte >> 4], list += digits[byte & 15];
        }
        list += "\r\n";
    }
    return list;
}

//@own: a line for each, ended as the list's writer likes
std::vector<std::string> PathsOfUriList(std::string_view list) {
    std::vector<std::string> paths;
    while (!list.empty()) {
        const std::size_t end = list.find_first_of("\r\n");
        if (std::string path = PathOfUri(list.substr(0, end)); !path.empty()) paths.push_back(std::move(path));
        list.remove_prefix(end == std::string_view::npos ? list.size() : end + 1);
    }
    return paths;
}

} // namespace Glassier::Platform
