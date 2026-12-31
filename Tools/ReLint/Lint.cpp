#include "Lint.h"

#include <algorithm>
#include <cctype>
#include <regex>

namespace {

std::string_view Trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

bool IsValidMark(std::string_view line) {
    static const std::regex re(R"(^//@re D [A-Za-z_][A-Za-z0-9_.]* \S.*$)");
    static const std::regex own(R"(^//@own: \S.*$)");
    const std::string text(Trim(line));
    return std::regex_match(text, re) || std::regex_match(text, own);
}

bool MentionsMark(std::string_view comment) {
    static const std::regex token(R"(@(re|own)\b)");
    const std::string text(comment);
    return std::regex_search(text, token);
}

bool StartsWithWord(std::string_view line, std::string_view word) {
    if (!line.starts_with(word)) return false;
    if (line.size() == word.size()) return true;
    const unsigned char next = static_cast<unsigned char>(line[word.size()]);
    return !(std::isalnum(next) || next == '_');
}

// Column-zero lines that are never the first line of a function definition.
bool IsExcludedStart(std::string_view line) {
    static constexpr std::string_view words[] = {
        "namespace", "struct", "class", "enum", "union", "extern", "template", "using", "typedef",
        "if", "for", "while", "switch", "catch", "else", "do", "return", "static_assert",
        // A GLSL interface block (layout(...) uniform | buffer Name { ... }): a declaration, never a function.
        "layout"};
    if (line.front() == '#' || line.front() == '}' || line.front() == '*') return true;
    if (line.starts_with("//") || line.starts_with("/*")) return true;
    return std::any_of(std::begin(words), std::end(words),
                       [&](std::string_view word) { return StartsWithWord(line, word); });
}

// Where a comment opens in a line: the signs inside a quoted text (a path such as "Resources/*.lproj") open none.
size_t FindComment(std::string_view line, std::string_view sign) {
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        if (quote) {
            if (line[i] == '\\') ++i;
            else if (line[i] == quote) quote = 0;
        } else if (line.substr(i).starts_with(sign)) {
            return i;
        } else if (line.substr(i).starts_with("//")) {
            return std::string_view::npos;
        } else if (line[i] == '"' || (line[i] == '\'' && (i == 0 || !std::isalnum(static_cast<unsigned char>(line[i - 1]))))) {
            quote = line[i];
        }
    }
    return std::string_view::npos;
}

int Balance(std::string_view text) {
    int depth = 0;
    for (const char c : text) {
        if (c == '(') ++depth;
        if (c == ')') --depth;
    }
    return depth;
}

} // namespace

LintResult LintSourceCounted(std::string_view path, std::string_view text) {
    std::vector<std::string> lines;
    {
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find('\n', start);
            if (end == std::string_view::npos) end = text.size();
            std::string line(text.substr(start, end - start));
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(std::move(line));
            start = end + 1;
        }
    }

    LintResult result;
    const auto report = [&](int line, std::string message) {
        result.findings.push_back({std::string(path), line, std::move(message)});
    };

    // Which lines sit inside a block comment, and any mark spelled wrongly in a comment.
    std::vector<bool> inBlock(lines.size(), false);
    bool block = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        inBlock[i] = block;
        std::string_view comment;
        if (block) {
            comment = line;
        } else {
            const size_t slashes = FindComment(line, "//");
            const size_t opening = FindComment(line, "/*");
            const size_t at = std::min(slashes, opening);
            if (at != std::string::npos) comment = std::string_view(line).substr(at);
        }
        if (MentionsMark(comment)) {
            const bool exact = !block && IsValidMark(line) && Trim(line).starts_with("//");
            if (!exact) {
                report(static_cast<int>(i) + 1,
                       "malformed provenance mark: use '//@re D <Image> <symbol>' or '//@own: <why>' alone on its line");
            }
        }
        if (block) {
            if (line.find("*/") != std::string::npos) block = false;
        } else {
            const size_t opening = FindComment(line, "/*");
            if (opening != std::string::npos && line.find("*/", opening + 2) == std::string::npos) block = true;
        }
    }

    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (inBlock[i] || line.empty() || line[0] == ' ' || line[0] == '\t') continue;
        if (IsExcludedStart(line) || line.find('(') == std::string::npos) continue;

        // The signature runs while its parentheses are open.
        size_t last = i;
        int depth = Balance(line);
        while (depth > 0 && last + 1 < lines.size()) {
            ++last;
            depth += Balance(lines[last]);
        }
        if (depth != 0) continue;
        const std::string_view tail = Trim(lines[last]);
        const bool opensHere = tail.ends_with("{") && !tail.ends_with("= {") && !tail.ends_with("={");
        const bool opensNext = last + 1 < lines.size() && lines[last + 1] == "{";
        if (!opensHere && !opensNext) continue;

        size_t first = i;
        while (first > 0 && StartsWithWord(lines[first - 1], "template")) --first;
        size_t above = first;
        while (above > 0 && Trim(lines[above - 1]).empty()) --above;
        const bool marked = above > 0 && IsValidMark(lines[above - 1]);

        ++result.functions;
        if (marked) {
            ++result.marked;
        } else {
            report(static_cast<int>(first) + 1,
                   "function has no provenance mark on the line above it ('//@re D <Image> <symbol>' or '//@own: <why>')");
        }
        i = last;
    }

    std::stable_sort(result.findings.begin(), result.findings.end(),
                     [](const Finding& a, const Finding& b) { return a.line < b.line; });
    return result;
}

std::vector<Finding> LintSource(std::string_view path, std::string_view text) {
    return LintSourceCounted(path, text).findings;
}

bool Linted(std::string_view fileName) {
    for (std::string_view extension : {".cpp", ".h", ".glsl", ".frag", ".vert", ".comp"})
        if (fileName.size() > extension.size() && fileName.ends_with(extension)) return true;
    return false;
}
