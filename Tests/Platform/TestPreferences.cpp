// The global domain's store (Platform\Preferences.h) and the XML property list it writes: a value written reads back the same, a key
// set keeps the others, a key removed goes, and the file outlives the process's own reading of it.
#include <Glassier/Asset/PropertyList.h>
#include <Glassier/Platform/Preferences.h>
#include <GlassierApp/Stage.h>

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace Glassier;

namespace {

// Where the preferences are kept from here on; an empty folder is the person's own place.
void KeepIn(const std::filesystem::path& folder) {
#ifdef _WIN32
    _wputenv_s(L"GLASSIER_PREFERENCES", folder.c_str());
#else
    if (folder.empty()) unsetenv("GLASSIER_PREFERENCES");
    else setenv("GLASSIER_PREFERENCES", folder.c_str(), 1);
#endif
}

Asset::Value Real(double value) {
    Asset::Value v;
    v.kind = Asset::Value::Kind::Real, v.real = value;
    return v;
}

Asset::Value TextValue(std::string value) {
    Asset::Value v;
    v.kind = Asset::Value::Kind::String, v.text = std::move(value);
    return v;
}

} // namespace

TEST_CASE("WriteXmlPropertyList: what it writes reads back the same") {
    Asset::Value root;
    root.kind = Asset::Value::Kind::Dictionary;
    root.entries.emplace("NSGlassTintAmount", Real(0.30000001192092896));
    root.entries.emplace("Name", TextValue("a <b> & \"c\" 'd'"));
    Asset::Value flag;
    flag.kind = Asset::Value::Kind::Boolean, flag.boolean = true;
    root.entries.emplace("Flag", flag);
    Asset::Value list;
    list.kind = Asset::Value::Kind::Array;
    Asset::Value number;
    number.kind = Asset::Value::Kind::Integer, number.integer = -42;
    list.items = {number, TextValue("x")};
    root.entries.emplace("List", list);
    // Bytes of every length past a whole group of three, among them a zero and the two characters past the letters and digits.
    for (const std::string& bytes : {std::string(), std::string("\0", 1), std::string("\xFB\xFF"), std::string("\xFB\xEF\xBE"), std::string("\x01\x02\x03\x04")}) {
        Asset::Value data;
        data.kind = Asset::Value::Kind::Data, data.text = bytes;
        root.entries.emplace("Data" + std::to_string(bytes.size()), data);
    }

    Asset::Value read;
    std::string error;
    REQUIRE(Asset::ParseXmlPropertyList(Asset::WriteXmlPropertyList(root), &read, &error));
    REQUIRE(read.kind == Asset::Value::Kind::Dictionary);
    CHECK(read.Find("NSGlassTintAmount")->real == 0.30000001192092896);
    CHECK(read.Find("Name")->text == "a <b> & \"c\" 'd'");
    CHECK(read.Find("Flag")->boolean);
    REQUIRE(read.Find("List")->items.size() == 2);
    CHECK(read.Find("List")->items[0].integer == -42);
    CHECK(read.Find("List")->items[1].text == "x");
    for (const char* const key : {"Data0", "Data1", "Data2", "Data3", "Data4"}) {
        CAPTURE(key);
        REQUIRE(read.Find(key) != nullptr);
        CHECK(read.Find(key)->kind == Asset::Value::Kind::Data);
        CHECK(read.Find(key)->text == root.Find(key)->text);
    }
    CHECK(Asset::ParseXmlPropertyList("<plist><data>\n\tAQID\n\tBA==\n</data></plist>", &read, &error));
    CHECK(read.text == "\x01\x02\x03\x04");
    CHECK_FALSE(Asset::ParseXmlPropertyList("<plist><data>A*ID</data></plist>", &read, &error));
    CHECK_FALSE(Asset::ParseXmlPropertyList("<plist><data>AQIDB</data></plist>", &read, &error));
}

TEST_CASE("Preferences: a key set keeps the others, a key removed goes, the file keeps them") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "GlassierPreferencesTest";
    std::filesystem::remove_all(folder);
    KeepIn(folder);
    CHECK(Platform::Preferences::DomainFile(Platform::Preferences::kGlobalDomain) == folder / ".GlobalPreferences.plist");
    CHECK_FALSE(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "NSGlassTintAmount"));

    std::string error;
    REQUIRE(Platform::Preferences::SetValue(Platform::Preferences::kGlobalDomain, "NSGlassTintAmount", Real(0.25), &error));
    REQUIRE(Platform::Preferences::SetValue(Platform::Preferences::kGlobalDomain, "Other", TextValue("kept"), &error));
    CHECK(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "NSGlassTintAmount")->real == 0.25);
    CHECK(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "Other")->text == "kept");

    REQUIRE(Platform::Preferences::SetValue(Platform::Preferences::kGlobalDomain, "NSGlassTintAmount", Real(0.75), &error));
    CHECK(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "NSGlassTintAmount")->real == 0.75);
    CHECK(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "Other")->text == "kept");
    REQUIRE(Platform::Preferences::SetValue(Platform::Preferences::kGlobalDomain, "Other", std::nullopt, &error));
    CHECK_FALSE(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "Other"));
    // No temporary file is left beside the domain's.
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) files += entry.is_regular_file() ? 1 : 0;
    CHECK(files == 1);

    KeepIn({});
    std::filesystem::remove_all(folder);
}

TEST_CASE("Preferences: a file that cannot be understood is kept beside the new one") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "GlassierPreferencesDamagedTest";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    KeepIn(folder);
    const std::filesystem::path file = Platform::Preferences::DomainFile("Mine");
    std::ofstream(file, std::ios::binary) << "<plist><dict><key>A</key>";
    std::string error;
    REQUIRE(Platform::Preferences::SetValue("Mine", "B", TextValue("new"), &error));
    CHECK(Platform::Preferences::CopyValue("Mine", "B")->text == "new");
    std::filesystem::path aside = file;
    aside += ".damaged";
    {
        std::ifstream kept(aside, std::ios::binary);
        CHECK(std::string(std::istreambuf_iterator<char>(kept), {}) == "<plist><dict><key>A</key>");
    }
    KeepIn({});
    std::filesystem::remove_all(folder);
}

TEST_CASE("Stage choices: saved and read back, nothing saved is the system's") {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "GlassierStageTest";
    std::filesystem::remove_all(folder);
    KeepIn(folder);
    CHECK_FALSE(App::SavedAppearance());
    CHECK(App::SavedStageChoices() == App::StageChoices{});

    std::string error;
    for (const App::AppearanceChoice appearance : {App::AppearanceChoice::Dark, App::AppearanceChoice::Light, App::AppearanceChoice::System})
        for (const App::BackdropKind backdrop : {App::BackdropKind::Grid, App::BackdropKind::Colour, App::BackdropKind::Photograph}) {
            App::StageChoices choices;
            choices.appearance = appearance, choices.backdrop = backdrop, choices.colour = {0.25f, 0.5f, 0.75f, 1.0f};
            choices.photograph = "pond", choices.file = backdrop == App::BackdropKind::Grid ? "C:/Fotos/Praia \xC3\xA0 tarde.jpg" : "";
            REQUIRE(App::SaveStageChoices(choices, &error));
            CHECK(App::SavedStageChoices() == choices);
        }
    CHECK_FALSE(App::SavedAppearance()); // the last saved was the system's
    // Light is both keys absent, Automatic leaves the style as it was.
    App::StageChoices light;
    light.appearance = App::AppearanceChoice::Light;
    REQUIRE(App::SaveStageChoices(light, &error));
    CHECK_FALSE(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "AppleInterfaceStyle"));
    CHECK_FALSE(Platform::Preferences::CopyValue(Platform::Preferences::kGlobalDomain, "AppleInterfaceStyleSwitchesAutomatically"));

    KeepIn({});
    std::filesystem::remove_all(folder);
}
