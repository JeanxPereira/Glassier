#include "Symbol/Svg.h"

#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>

namespace Glassier::Symbol::Svg {

namespace {

//@own: an attribute's value after `from`
std::string Attribute(const std::string& text, const std::string& name, std::size_t from) {
    const std::size_t at = text.find(name + "=\"", from);
    if (at == std::string::npos) return {};
    const std::size_t start = at + name.size() + 2;
    return text.substr(start, text.find('"', start) - start);
}

//@own: the numbers of a list, a sign or a second point starting the next one
std::vector<double> Numbers(const std::string& list) {
    std::vector<double> out;
    for (std::size_t i = 0; i < list.size();) {
        const char c = list[i];
        if (!(c == '-' || c == '+' || c == '.' || (c >= '0' && c <= '9'))) {
            ++i;
            continue;
        }
        char* end = nullptr;
        out.push_back(std::strtod(list.c_str() + i, &end));
        i = static_cast<std::size_t>(end - list.c_str());
    }
    return out;
}

// The declarations of a class of the document's <style>, its name with what follows the colon: ".hierarchical-0:primary".
//@own: the text between the braces after the name, cut at its semicolons
std::vector<std::pair<std::string, std::string>> Declarations(const std::string& text, const std::string& name) {
    std::vector<std::pair<std::string, std::string>> out;
    const std::size_t at = text.find(name + "{");
    if (at == std::string::npos) return out;
    const std::size_t from = at + name.size() + 1, to = text.find('}', from);
    if (to == std::string::npos) return out;
    for (std::size_t i = from; i < to;) {
        const std::size_t end = std::min(text.find(';', i), to), colon = text.find(':', i);
        if (colon < end) out.emplace_back(text.substr(i, colon - i), text.substr(colon + 1, end - colon - 1));
        i = end + 1;
    }
    return out;
}

//@own: a path's commands mapped through the group's matrix
bool ReadCommands(const std::string& d, const std::vector<double>& m, std::vector<PathCommand>* commands) {
    double x = 0.0, y = 0.0;
    for (std::size_t i = 0; i < d.size();) {
        const char letter = d[i];
        std::size_t next = i + 1;
        while (next < d.size() && !((d[next] >= 'A' && d[next] <= 'Z') || (d[next] >= 'a' && d[next] <= 'd') || (d[next] >= 'f' && d[next] <= 'z'))) ++next;
        std::vector<double> v = Numbers(d.substr(i + 1, next - i - 1));
        i = next;
        if (letter == 'Z') {
            commands->push_back({'Z', {}});
            continue;
        }
        if (letter == 'H' && v.size() == 1) v = {v[0], y};
        else if (letter == 'V' && v.size() == 1) v = {x, v[0]};
        const std::size_t each = letter == 'C' ? 6 : letter == 'Q' ? 4 : 2;
        if ((letter != 'M' && letter != 'L' && letter != 'H' && letter != 'V' && letter != 'C' && letter != 'Q') || v.empty() || v.size() % each != 0) return false;
        x = v[v.size() - 2], y = v[v.size() - 1];
        for (std::size_t k = 0; k < v.size(); k += each) {
            PathCommand command;
            command.letter = letter == 'C' || letter == 'Q' ? letter : letter == 'M' && k == 0 ? 'M' : 'L';
            for (std::size_t p = k; p < k + each; p += 2) {
                command.values.push_back(m[0] * v[p] + m[2] * v[p + 1] + m[4]);
                command.values.push_back(m[1] * v[p] + m[3] * v[p + 1] + m[5]);
            }
            commands->push_back(std::move(command));
        }
    }
    return true;
}

} // namespace

//@own: the group's paths, each with its classes and what they declare
bool DecodeMaster(const std::string& text, OutlineMaster* master, std::string* error) {
    const auto fail = [&](const char* why) {
        *error = why;
        return false;
    };
    const std::vector<double> box = Numbers(Attribute(text, "viewBox", 0));
    const std::size_t group = text.find("<g");
    if (box.size() != 4 || group == std::string::npos) return fail("no viewBox or group");
    const std::vector<double> m = Numbers(Attribute(text, "transform", group));
    std::size_t path = text.find("<path", group);
    if (m.size() != 6 || path == std::string::npos) return fail("no matrix or path");
    for (std::size_t i = 0; i < 4; ++i) master->viewBox[i] = box[i];
    OutlineGroup out;
    out.id = "s";
    for (std::size_t i = 0; i < 6; ++i) out.matrix[i] = m[i];
    for (; path != std::string::npos; path = text.find("<path", path + 1)) {
        const std::string element = text.substr(path, text.find('>', path) - path);
        OutlinePath shape;
        const std::string names = Attribute(element, "class", 0);
        for (std::size_t i = 0; i < names.size();) {
            const std::size_t end = std::min(names.find(' ', i), names.size());
            if (end > i) shape.classes.push_back("." + names.substr(i, end - i));
            i = end + 1;
        }
        for (const std::string& name : shape.classes)
            for (auto& property : Declarations(text, name))
                if (std::ranges::find(shape.styles, property) == shape.styles.end()) shape.styles.push_back(std::move(property));
        if (!ReadCommands(Attribute(element, " d", 0), m, &shape.commands)) return fail("a path command that is not read");
        out.paths.push_back(std::move(shape));
    }
    master->groups.push_back(std::move(out));
    return true;
}

} // namespace Glassier::Symbol::Svg
