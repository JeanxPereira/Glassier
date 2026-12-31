// Apple's tables read in place: NotificationCenter.app's Localizable.loctable (the card dates, Notes System\NotificationsLayout26B131.md
// 15.1) and AppearancePreferencesFramework's, for chosen user languages.
#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Locations.h>

#include <doctest/doctest.h>

#include <iostream>
#include <memory>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier::Asset;

namespace {

std::shared_ptr<const Bundle> Open(const std::filesystem::path& path) {
    if (AssetFile(path).empty()) return nullptr;
    std::string error;
    std::shared_ptr<const Bundle> bundle = Bundle::Open(AssetRoot() / path, &error);
    REQUIRE_MESSAGE(bundle, error);
    return bundle;
}

std::string Counted(const Bundle& bundle, const char* key, std::int64_t count, const std::vector<std::string>& languages, const char* locale) {
    const FormatArgument argument = count;
    return Format(bundle.Localized(key, {}, {}, languages), std::span(&argument, 1), locale);
}

} // namespace

TEST_CASE("NotificationCenter.app: the dates' strings in English and Brazilian Portuguese") {
    const auto bundle = Open("System/Library/CoreServices/NotificationCenter.app");
    if (!bundle) {
        Unverified() << "NOT VERIFIED: NotificationCenter.app is absent under Assets; run ExtractApple\n";
        return;
    }
    CHECK(bundle->DevelopmentRegion() == "en");
    CHECK(bundle->LanguageSearchList({"pt-BR"}).front() == "pt_BR");
    CHECK(bundle->Localized("now", {}, {}, {"en-US"}).text == "now");
    CHECK(Counted(*bundle, "MIN_AGO", 1, {"en-US"}, "en_US") == "1m ago");
    CHECK(Counted(*bundle, "MIN_AGO", 5, {"en-US"}, "en_US") == "5m ago");
    CHECK(Counted(*bundle, "DAYS_AGO", 3, {"en-US"}, "en_US") == "3 days ago");
    CHECK(Counted(*bundle, "MIN_AGO", 5, {"pt-BR"}, "pt_BR") == "h\xC3\xA1 5 min");
    CHECK(Counted(*bundle, "MIN_AGO", 0, {"pt-BR"}, "pt_BR") == "agora");
    // The column's own labels (Text(LocalizedStringKey) in the app's main bundle).
    CHECK(bundle->Localized("Clear All", {}, {}, {"pt-BR"}).text == "Limpar Tudo");
    CHECK(bundle->Localized("Show less", {}, {}, {"pt-BR"}).text == "Mostrar menos");
    CHECK(bundle->Localized("Notification Center", {}, {}, {"en"}).text == "Notification Center");
    CHECK(bundle->Seams().empty());
}

TEST_CASE("AppearancePreferencesFramework: the preview's strings are keyed by their English text") {
    const auto bundle = Open(PrivateFramework({}, "AppearancePreferencesFramework"));
    if (!bundle) {
        Unverified() << "NOT VERIFIED: AppearancePreferencesFramework is absent under Assets; run ExtractApple\n";
        return;
    }
    CHECK(bundle->Localized("Liquid Glass", {}, {}, {"en"}).text == "Liquid Glass");
    CHECK(bundle->Localized("Liquid Glass", {}, {}, {"en"}).localization == "en");
    CHECK(bundle->Localized("No such key", {}, {}, {"de"}).text == "No such key");
}
