#pragma once

#include <string>
#include <string_view>
#include <vector>

struct Finding {
    std::string file;
    int line;
    std::string message;
};

struct LintResult {
    std::vector<Finding> findings;
    int functions = 0;
    int marked = 0;
};

// Whether a file of the library is linted, by its name: C++ sources and headers, and the GLSL kernels (.glsl, .frag, .vert,
// .comp).
bool Linted(std::string_view fileName);

// Lints one source text. `path` only labels the findings.
LintResult LintSourceCounted(std::string_view path, std::string_view text);
std::vector<Finding> LintSource(std::string_view path, std::string_view text);
