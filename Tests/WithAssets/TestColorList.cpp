#include <doctest/doctest.h>

#include "../AppleResources.h"

#include <Glassier/Asset/ColorList.h>
#include <Glassier/Asset/Locations.h>
#include "../Unverified.h"

TEST_CASE("ReadColorList: the Crayons list's 48 colours in their order, sRGB from the embedded profile") {
    const std::filesystem::path folder = AssetFile(Glassier::Asset::SystemColorLists({}) / "Crayons.clr");
    if (folder.empty()) {
        Unverified() << "NOT VERIFIED: Crayons.clr is absent under Assets; run ExtractApple\n";
        return;
    }
    std::string error;
    const auto list = Glassier::Asset::ReadColorList(folder, &error);
    REQUIRE_MESSAGE(list, error);
    REQUIRE(list->colors.size() == 48);
    CHECK(list->colors.front().name == "Licorice");
    CHECK(list->colors[11].name == "Snow");
    const auto& banana = list->colors[38];
    CHECK(banana.name == "Banana");
    REQUIRE(banana.color);
    CHECK(banana.color->r == doctest::Approx(0.9995340705));
    CHECK(banana.color->b == doctest::Approx(0.4726552367));
}
