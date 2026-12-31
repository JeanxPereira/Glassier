#include "AppleFiles.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace AppleFiles {

//@own: copies each of `paths` from the system's root to the same path under <out>, a folder with everything in it; 0 on success, 2 when one is missing or cannot be copied
int Copy(std::span<const char* const> paths, const std::string& root, const std::string& out) {
    int status = 0;
    for (const char* const relative : paths) {
        const fs::path source = fs::path(root) / relative, target = fs::path(out) / relative;
        std::error_code error;
        if (!fs::exists(source, error)) {
            std::printf("NOT VERIFIED: missing in the system root: %s\n", source.generic_string().c_str());
            status = 2;
            continue;
        }
        fs::create_directories(target.parent_path(), error);
        fs::copy(source, target, fs::copy_options::overwrite_existing | fs::copy_options::recursive, error);
        if (error) {
            std::printf("NOT VERIFIED: cannot copy %s: %s\n", relative, error.message().c_str());
            status = 2;
        }
    }
    if (status == 0) std::printf("%zu files and folders copied to %s\n", paths.size(), out.c_str());
    return status;
}
//@own: the language folders of each of `folders` copied; 0 on success, 2 when a folder has none or one cannot be copied
int CopyLanguages(std::span<const char* const> folders, const std::string& root, const std::string& out) {
    std::vector<std::string> paths;
    int status = 0;
    for (const char* const relative : folders) {
        std::error_code error;
        const std::size_t before = paths.size();
        for (const auto& entry : fs::directory_iterator(fs::path(root) / relative, error))
            if (entry.path().extension() == ".lproj") paths.push_back((fs::path(relative) / entry.path().filename()).generic_string());
        if (paths.size() == before) std::printf("NOT VERIFIED: no language folders in %s\n", (fs::path(root) / relative).generic_string().c_str()), status = 2;
    }
    std::vector<const char*> names;
    for (const std::string& path : paths) names.push_back(path.c_str());
    return std::max(status, Copy(names, root, out));
}

} // namespace AppleFiles
