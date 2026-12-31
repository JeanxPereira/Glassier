// The CoreGlyphs catalog read in place (Assets/.../CoreGlyphs.bundle/Contents/Resources/Assets.car), against the values
// Notes\CoreUI\AssetCatalog26B131.md read from the same file: globe's facet, its regular master's key and CSI.
#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Symbol/SymbolCatalog.h>

#include "../../AppleResources.h"

#include <doctest/doctest.h>

#include <cstring>
#include <iostream>
#include "../../Unverified.h"

using namespace Glassier::Asset;

namespace {

std::filesystem::path PublicCar() { return AssetFile(CoreGlyphsBundle({}) / "Contents/Resources/Assets.car"); }

} // namespace

TEST_CASE("Catalog: globe's facet, its regular master's key, CSI, metrics TLV and BVG payload") {
    const std::filesystem::path car = PublicCar();
    if (car.empty()) {
        Unverified() << "NOT VERIFIED: Assets/.../CoreGlyphs.bundle/Contents/Resources/Assets.car is absent; run ExtractApple from the repository root\n";
        return;
    }
    std::string error;
    const std::unique_ptr<Catalog> catalog = Catalog::Open(car, &error);
    REQUIRE_MESSAGE(catalog != nullptr, error);
    CHECK(catalog->KeyFormat() == std::vector<std::uint16_t>{7, 13, 1, 2, 4, 17, 8, 9, 10, 14, 12, 19, 18, 25, 26, 27});

    const auto facet = catalog->Facet("globe");
    REQUIRE(facet.has_value());
    REQUIRE(facet->size() == 4);
    CHECK(((*facet)[0].id == kElement && (*facet)[0].value == 85));
    CHECK(((*facet)[1].id == kPart && (*facet)[1].value == 181));
    CHECK(((*facet)[2].id == kIdentifier && (*facet)[2].value == 1855));
    CHECK(((*facet)[3].id == kDeploymentTarget && (*facet)[3].value == 13));
    CHECK_FALSE(catalog->Facet("glob").has_value());

    std::vector<Attribute> key = *facet;
    key[1].value = 59;
    key.push_back({kScale, 1});
    key.push_back({kGlyphWeight, 4});
    key.push_back({kGlyphSize, 1});
    const std::vector<std::uint8_t> expected = {0x00, 0x00, 0x00, 0x00, 0x55, 0x00, 0x3b, 0x00, 0x00, 0x00, 0x3f, 0x07, 0x00, 0x00, 0x00, 0x00,
                                                0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0d, 0x00, 0x04, 0x00, 0x01, 0x00};
    CHECK(catalog->KeyBytes(key) == expected);

    const auto value = catalog->Rendition(key);
    REQUIRE(value.has_value());
    const auto csi = ParseCsi(*value, &error);
    REQUIRE_MESSAGE(csi.has_value(), error);
    CHECK(csi->layout == 1022);
    CHECK(csi->name == "globe.svg");
    const auto metrics = FindTlv(csi->tlvs, 1018);
    REQUIRE(metrics.has_value());
    CHECK(metrics->size() == 64);
    // The payload: 'DWAR', flags 0, length, then the BVG.
    REQUIRE(csi->payload.size() >= 16);
    CHECK(std::memcmp(csi->payload.data(), "DWAR", 4) == 0);
    CHECK(std::memcmp(csi->payload.data() + 12, "BVG ", 4) == 0);

    key[4].value = 2;   // glyphWeight 2: no stored thin master
    CHECK_FALSE(catalog->Rendition(key).has_value());
}
