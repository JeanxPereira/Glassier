#include <Glassier/Asset/Languages.h>

#include <Glassier/Platform/Locale.h>

#include <algorithm>
#include <limits>
#include <optional>
#include <map>
#include <string_view>

namespace Glassier::Asset {

namespace {

// Table A (off_1EB189720): an identifier's canonical form.
const std::map<std::string_view, std::string_view> kCanonical = {
    {"arabic", "ar"},       {"chinese", "zh_Hans"}, {"danish", "da"},          {"dutch", "nl"},           {"english", "en"},
    {"finnish", "fi"},      {"french", "fr"},       {"german", "de"},          {"italian", "it"},         {"japanese", "ja"},
    {"korean", "ko"},       {"no_NO", "nb_NO"},     {"norwegian", "nb"},       {"polish", "pl"},          {"portuguese", "pt"},
    {"russian", "ru"},      {"spanish", "es"},      {"swedish", "sv"},         {"thai", "th"},            {"turkish", "tr"},
    {"yue_CN", "yue_Hans_CN"}, {"yue_HK", "yue_Hant_HK"}, {"zh_CN", "zh_Hans_CN"}, {"zh_HK", "zh_Hant_HK"}, {"zh_MO", "zh_Hant_MO"},
    {"zh_SG", "zh_Hans_SG"}, {"zh_TW", "zh_Hant_TW"}};

// Table B (off_1E064B220): the language two identifiers are compared by.
const std::map<std::string_view, std::string_view> kSameLanguage = {{"ars", "ar"}, {"hi", "en"}, {"nb", "no"}, {"nn", "no"}, {"wuu", "zh"}};

// Table C (off_1EB1898D0): a locale's parent, before ICU's own.
//@re D libicucore ualoc_localizationsToUse
const std::map<std::string, std::string>& Parents() {
    static const std::map<std::string, std::string> parents = [] {
        std::map<std::string, std::string> table = {
            {"ars", "ar"},          {"es_MX", "es_419"},      {"wuu", "wuu_Hans"},    {"wuu_Hans", "zh_Hans"}, {"wuu_Hant", "zh_Hant"},
            {"yue", "yue_Hant"},    {"yue_HK", "zh_Hant_HK"}, {"yue_Hans", "zh_Hans"}, {"yue_Hant", "yue_HK"},  {"zh_HK", "zh_Hant"},
            {"zh_Hant", "zh_TW"},   {"zh_Hant_HK", "zh_HK"},  {"zh_TW", "root"},       {"en_GB", "en_001"},     {"en_CY", "en_150"},
            {"en_150", "en_GB"}};
        for (const char* region : {"CC", "CK", "CX", "NF", "NR", "NU", "NZ", "PG", "WS"}) table[std::string("en_") + region] = "en_AU";
        for (const char* region : {"AG", "AI", "AU", "BB", "BD", "BM", "BN", "BS", "BW", "BZ", "DG", "DM", "FJ", "FK", "GD", "GG", "GH",
                                   "GI", "GM", "GY", "HK", "IE", "IM", "IN", "IO", "JE", "JM", "KE", "KI", "KN", "KY", "LC", "LK", "LS",
                                   "MO", "MS", "MT", "MU", "MV", "MW", "MY", "NA", "NG", "PK", "PN", "SB", "SC", "SD", "SG", "SH", "SL",
                                   "SS", "SZ", "TC", "TO", "TT", "TV", "TZ", "UG", "VC", "VG", "VU", "ZA", "ZM", "ZW"})
            table[std::string("en_") + region] = "en_GB";
        return table;
    }();
    return parents;
}

// An identifier as the matcher compares it.
struct Parsed {
    std::string base, canonical, language, mapped;
};

// The base name, its canonical form (table A; ICU's "replacement" alias lookup is not ported), the canonical form's
// language and that language through table B.
//@re D libicucore ualoc_localizationsToUse
Parsed Parse(const std::string& id) {
    Parsed p;
    p.base = Platform::LocaleBaseName(id);
    if (p.base.empty()) p.base = id;
    const auto canonical = kCanonical.find(p.base);
    p.canonical = canonical != kCanonical.end() ? std::string(canonical->second) : p.base;
    p.language = Platform::LocaleLanguage(p.canonical);
    const auto same = kSameLanguage.find(p.language);
    p.mapped = same != kSameLanguage.end() ? std::string(same->second) : p.language;
    return p;
}

// The canonical form; when it has a region (and is not es_MX or zh_Hant_TW) its minimized form; then parents by table C,
// else ICU's (uloc_getParent; ures_getLocParent's resource data is not ported); up to root, at most 9.
//@re D libicucore ualoc_localizationsToUse
std::vector<std::string> Chain(const std::string& canonical) {
    std::vector<std::string> chain{canonical};
    if (!Platform::LocaleRegion(canonical).empty() && canonical != "es_MX" && canonical != "zh_Hant_TW") {
        const std::string minimized = Platform::LocaleMinimized(canonical);
        if (!minimized.empty()) chain.push_back(minimized);
    }
    while (chain.size() < 9 && chain.back() != "root") {
        const auto parent = Parents().find(chain.back());
        std::string next = parent != Parents().end() ? parent->second : Platform::LocaleParent(chain.back());
        if (next.empty()) next = "root";
        chain.push_back(next);
    }
    return chain;
}

} // namespace

//@re D libicucore ualoc_localizationsToUse
std::vector<std::string> LocalizationsToUse(const std::vector<std::string>& preferred, const std::vector<std::string>& available) {
    std::vector<Parsed> offered;
    for (const std::string& id : available) offered.push_back(Parse(id));
    std::optional<std::size_t> match, lastResort;
    for (const std::string& want : preferred) {
        const Parsed p = Parse(want);
        std::optional<std::size_t> exact, canonical, chained;
        int best = std::numeric_limits<int>::max();
        std::vector<std::string> wanted;
        for (std::size_t i = 0; i < offered.size(); ++i) {
            const Parsed& o = offered[i];
            if (o.base == p.base) {
                exact = i;
                break;
            }
            if (o.canonical == p.canonical) {
                if (!canonical) canonical = i;
                continue;
            }
            if (o.mapped != p.mapped) continue;
            // pt_PT asked and pt_BR offered is held back while anything else matches.
            if (p.canonical == "pt_PT" && o.canonical == "pt_BR") {
                if (!lastResort) lastResort = i;
                continue;
            }
            if (wanted.empty()) wanted = Chain(p.canonical);
            const std::vector<std::string> theirs = Chain(o.canonical);
            for (std::size_t a = 0; a < wanted.size(); ++a) {
                const auto b = std::find(theirs.begin(), theirs.end(), wanted[a]);
                if (b == theirs.end() || wanted[a] == "root") continue;
                const int sum = static_cast<int>(a + static_cast<std::size_t>(b - theirs.begin())) + (o.language != p.language ? 1 : 0);
                if (sum < best) best = sum, chained = i;
                break;
            }
        }
        match = exact ? exact : canonical ? canonical : chained;
        if (match) break;
    }
    if (!match) match = lastResort;
    if (!match) {
        if (std::find(available.begin(), available.end(), "zxx") != available.end()) return {"zxx"};
        return {};
    }
    // The match, then every other offered entry whose canonical form is on the match's chain, chain order first.
    std::vector<std::string> out{available[*match]};
    const std::string& matched = offered[*match].canonical;
    for (const std::string& link : Chain(matched)) {
        for (std::size_t i = 0; i < offered.size(); ++i) {
            const bool admitted = offered[i].canonical == link || (matched == "zh_Hant_HK" && offered[i].canonical == "zh_Hant_TW");
            if (admitted && std::find(out.begin(), out.end(), available[i]) == out.end()) out.push_back(available[i]);
        }
    }
    return out;
}

} // namespace Glassier::Asset
