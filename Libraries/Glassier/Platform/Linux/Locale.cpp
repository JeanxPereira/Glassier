#include "../SystemLocale.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace Glassier::Platform {

namespace {

//@own: a POSIX locale name ("pt_BR.UTF-8@euro") without its codeset and modifier; empty for the C locale
std::string Bare(std::string_view name) {
    name = name.substr(0, name.find_first_of(".@"));
    return name == "C" || name == "POSIX" ? std::string() : std::string(name);
}

//@own: the first of the variables that is set, as setlocale reads them
std::string First(std::initializer_list<const char*> variables) {
    for (const char* variable : variables)
        if (const char* value = std::getenv(variable); value != nullptr && value[0] != '\0') return Bare(value);
    return {};
}

} // namespace

//@own: LANGUAGE's list, else the messages' locale, as gettext takes them
std::vector<std::string> SystemLanguages() {
    std::vector<std::string> languages;
    const auto add = [&](std::string name) {
        std::ranges::replace(name, '_', '-');
        if (!name.empty() && std::ranges::find(languages, name) == languages.end()) languages.push_back(std::move(name));
    };
    const std::string messages = First({"LC_ALL", "LC_MESSAGES", "LANG"});
    if (const char* list = std::getenv("LANGUAGE"); list != nullptr && !messages.empty())
        for (std::string_view rest = list; !rest.empty();) {
            const std::size_t colon = std::min(rest.find(':'), rest.size());
            add(Bare(rest.substr(0, colon)));
            rest.remove_prefix(std::min(colon + 1, rest.size()));
        }
    add(messages);
    return languages;
}

//@own: the time formats' locale
std::string SystemLocale() { return First({"LC_ALL", "LC_TIME", "LANG"}); }

//@own: nothing over the locale is asked: a desktop's own clock setting is its shell's
std::optional<bool> SystemTwelveHourClock() { return std::nullopt; }

} // namespace Glassier::Platform
