// The localized-string lookup's rules (Notes\CoreFoundation\LocalizedStrings26B131.md): the XML property list, the language
// matcher's cases, the table's source order and missing-key answer, and the plural choice of a %#@name@ variable.
#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Languages.h>
#include <Glassier/Asset/PropertyList.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Glassier::Asset;

namespace {

Value Parsed(const std::string& xml) {
    Value value;
    std::string error;
    REQUIRE_MESSAGE(ParseXmlPropertyList(xml, &value, &error), error);
    return value;
}

// A bundle written for a test: Resources/<path> = <text> for each file.
std::filesystem::path MakeBundle(const char* name, const std::vector<std::pair<std::string, std::string>>& files) {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(root);
    for (const auto& [path, text] : files) {
        const std::filesystem::path file = root / "Resources" / path;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }
    return root;
}

std::string Plist(const std::string& body) {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"x\">\n<plist version=\"1.0\">" + body + "</plist>";
}

} // namespace

TEST_CASE("XML property list: dictionaries, arrays, strings with entities, integers, reals and booleans") {
    const Value v = Parsed(Plist("<dict><key>a&amp;b</key><string>x &lt; y &#233;</string><key>n</key><integer>-3</integer>"
                                 "<key>r</key><real>1.5</real><key>t</key><true/><key>list</key><array><string>en</string><string/></array>"
                                 "<key>empty</key><dict/></dict>"));
    REQUIRE(v.kind == Value::Kind::Dictionary);
    CHECK(v.Find("a&b")->text == "x < y \xC3\xA9");
    CHECK(v.Find("n")->integer == -3);
    CHECK(v.Find("r")->real == 1.5);
    CHECK(v.Find("t")->boolean);
    REQUIRE(v.Find("list")->items.size() == 2);
    CHECK(v.Find("list")->items[1].text.empty());
    CHECK(v.Find("empty")->entries.empty());
    Value bad;
    std::string error;
    CHECK_FALSE(ParseXmlPropertyList("<plist><date>2026</date></plist>", &bad, &error));
}

TEST_CASE("LocalizationsToUse: exact, canonical, parent chain, the pt_PT hold-back, and no match") {
    CHECK(LocalizationsToUse({"pt-BR"}, {"en", "pt_BR", "pt_PT"}).front() == "pt_BR");
    CHECK(LocalizationsToUse({"zh-Hant-TW"}, {"en", "zh_TW", "zh_CN"}).front() == "zh_TW");   // table A
    CHECK(LocalizationsToUse({"en-AU"}, {"en", "en_GB"}).front() == "en_GB");                // table C
    CHECK(LocalizationsToUse({"en-US"}, {"de", "en", "en_GB"}).front() == "en");
    CHECK(LocalizationsToUse({"fr-CA"}, {"en", "fr"}) == std::vector<std::string>{"fr"});
    CHECK(LocalizationsToUse({"pt-PT", "en"}, {"pt_BR", "en"}).front() == "en");             // pt_BR held back
    CHECK(LocalizationsToUse({"pt-PT"}, {"pt_BR", "de"}).front() == "pt_BR");                // the last resort
    CHECK(LocalizationsToUse({"de", "fr"}, {"en", "fr"}).front() == "fr");                   // the first preference with a match
    CHECK(LocalizationsToUse({"ja"}, {"en", "de"}).empty());
    CHECK(LocalizationsToUse({"ja"}, {"en", "zxx"}) == std::vector<std::string>{"zxx"});
}

TEST_CASE("Bundle: the search list ends with the development region; a missing key answers the value, else the key") {
    const auto path = MakeBundle("GlassierBundleMissing", {
        {"Info.plist", Plist("<dict><key>CFBundleDevelopmentRegion</key><string>en</string></dict>")},
        {"de.lproj/Localizable.strings", Plist("<dict><key>Hello</key><string>Hallo</string></dict>")},
        {"en.lproj/Localizable.strings", Plist("<dict><key>Hello</key><string>Hello!</string></dict>")}});
    std::string error;
    const auto bundle = Bundle::Open(path, &error);
    REQUIRE_MESSAGE(bundle, error);
    CHECK(bundle->LanguageSearchList({"de-DE"}) == std::vector<std::string>{"de", "en"});
    CHECK(bundle->LanguageSearchList({"ja"}) == std::vector<std::string>{"en"});
    CHECK(bundle->Localized("Hello", {}, {}, {"de-DE"}).text == "Hallo");
    CHECK(bundle->Localized("Hello", {}, {}, {"ja"}).text == "Hello!");
    CHECK(bundle->Localized("Gone", "fallback", {}, {"de"}).text == "fallback");
    CHECK(bundle->Localized("Gone", "", {}, {"de"}).text == "Gone");
    CHECK(bundle->Localized("Hello", {}, "Other", {"de"}).text == "Hello");
}

TEST_CASE("Bundle: a .strings entry beats the stringsdict's only when its language comes first") {
    const auto path = MakeBundle("GlassierBundleOrder", {
        {"Info.plist", Plist("<dict><key>CFBundleDevelopmentRegion</key><string>en</string></dict>")},
        {"en.lproj/Localizable.strings", Plist("<dict><key>K</key><string>strings</string></dict>")},
        {"en.lproj/Localizable.stringsdict", Plist("<dict><key>K</key><dict><key>NSStringLocalizedFormatKey</key><string>dict</string></dict></dict>")}});
    std::string error;
    const auto bundle = Bundle::Open(path, &error);
    REQUIRE_MESSAGE(bundle, error);
    const LocalizedString found = bundle->Localized("K", {}, {}, {"en"});
    CHECK(found.text == "dict");   // the same language: the stringsdict wins
    CHECK(found.configuration.has_value());
}

TEST_CASE("Format: a plural variable takes zero first, then ICU's category, then one for 1, else other") {
    const Value entry = Parsed(Plist("<dict><key>NSStringLocalizedFormatKey</key><string>%#@n@ left</string><key>n</key><dict>"
                                     "<key>NSStringFormatSpecTypeKey</key><string>NSStringPluralRuleType</string>"
                                     "<key>NSStringFormatValueTypeKey</key><string>d</string>"
                                     "<key>zero</key><string>none</string><key>one</key><string>%d item</string>"
                                     "<key>few</key><string>%d items (few)</string><key>other</key><string>%d items</string></dict></dict>"));
    const Value lacking = Parsed(Plist("<dict><key>n</key><dict><key>NSStringFormatSpecTypeKey</key><string>NSStringPluralRuleType</string>"
                                       "<key>one</key><string>one</string><key>other</key><string>other</string></dict></dict>"));
    LocalizedString format{"%#@n@ left", entry, "en"};
    const auto with = [&](FormatArgument a, const char* locale) { return Format(format, std::span(&a, 1), locale); };
    CHECK(with(std::int64_t(0), "en") == "none left");
    CHECK(with(std::int64_t(1), "en") == "1 item left");
    CHECK(with(std::int64_t(5), "en") == "5 items left");
    CHECK(with(std::int64_t(3), "pl") == "3 items (few) left");   // Polish: 2 to 4 are "few"
    CHECK(with(std::int64_t(1), "ja") == "1 items left");         // Japanese is "other" only, and the table has it
    CHECK(with(2.5, "en") == "2 items left");
    // Polish 3 is "few", which this variable lacks: other; an integer 1 whose category is missing takes one.
    const Value& variable = *lacking.Find("n");
    CHECK(*ResolvedFormat(variable, std::int64_t(3), "pl") == "other");
    CHECK(*ResolvedFormat(variable, std::int64_t(1), "pl") == "one");
    LocalizedString plain{"%2$@ and %1$d%%", std::nullopt, "en"};
    const FormatArgument args[] = {std::int64_t(7), std::string("x")};
    CHECK(Format(plain, args, "en") == "x and 7%");
}

TEST_CASE("Format: a technical term takes its language's rule, and what goes from right to left is kept apart") {
    const auto with = [](const char* format, const char* term, const char* locale) {
        const FormatArgument argument = std::string(term);
        return Format({format, std::nullopt, locale}, {&argument, 1}, locale);
    };
    CHECK(with("\u0e17\u0e35\u0e48%[tt]@\u0e40\u0e1b\u0e47\u0e19", "John", "th") == "\u0e17\u0e35\u0e48 John \u0e40\u0e1b\u0e47\u0e19");
    CHECK(with("\u0e17\u0e35\u0e48%[tt]@", "\u0e44\u0e17\u0e22", "th") == "\u0e17\u0e35\u0e48\u0e44\u0e17\u0e22");
    CHECK(with("%1$[tt]@\u306e", "John", "ja-JP") == "John\u306e");
    CHECK(with("%[tt]@", "TV 2", "zh-Hans-CN") == "\u201cTV 2\u201d");
    CHECK(with("%[tt]@", "TV 2", "zh-Hant-TW") == "\u300cTV 2\u300d");
    CHECK(with("%[tt]@", "TV 2", "pt-BR") == "TV 2");
    CHECK(with("\u05e2\u05dc %@", "00:1A", "he") == "\u05e2\u05dc \u2068" "00:1A\u2069");
    CHECK(with("%@ \u05e2\u05dc", "TV", "he") == "\u2068TV\u2069 \u05e2\u05dc");
}
