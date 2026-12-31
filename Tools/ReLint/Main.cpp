#include "Lint.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc != 2) {
        std::puts("NOT VERIFIED: usage: ReLint <root>");
        return 2;
    }
    const fs::path root = argv[1];
    std::vector<fs::path> files;
    // The kit, or the system's surfaces over it, which have a repository of their own.
    bool found = false;
    for (const char* const name : {"Glassier", "GlassierShell"}) {
        const fs::path library = root / "Libraries" / name;
        std::error_code error;
        if (!fs::is_directory(library, error)) continue;
        found = true;
        for (const fs::directory_entry& entry : fs::recursive_directory_iterator(library)) {
            if (!entry.is_regular_file()) continue;
            if (!Linted(entry.path().filename().string())) continue;
            const fs::path relative = fs::relative(entry.path(), library);
            // Desktop/ reads the person's own system, as GlassierApp does: nothing there has a counterpart of Apple's.
            if (*relative.begin() == "Include" || *relative.begin() == "Desktop") continue;
            files.push_back(entry.path());
        }
    }
    if (!found) {
        std::printf("NOT VERIFIED: %s has neither library\n", root.generic_string().c_str());
        return 2;
    }
    std::sort(files.begin(), files.end());

    int functions = 0;
    int marked = 0;
    int findings = 0;
    for (const fs::path& file : files) {
        std::ifstream stream(file, std::ios::binary);
        std::stringstream text;
        text << stream.rdbuf();
        const std::string label = fs::relative(file, root).generic_string();
        const LintResult result = LintSourceCounted(label, text.str());
        functions += result.functions;
        marked += result.marked;
        for (const Finding& finding : result.findings) {
            std::printf("%s:%d: %s\n", finding.file.c_str(), finding.line, finding.message.c_str());
            ++findings;
        }
    }
    std::printf("coverage: %d / %d functions in %zu files\n", marked, functions, files.size());
    return findings == 0 ? 0 : 1;
}
