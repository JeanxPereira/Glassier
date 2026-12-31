#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Text/FontCascade.h>

#include <doctest/doctest.h>

#include <string>

#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;

TEST_CASE("UseScripts: a face without a cascade of its own is measured with the script's font, and Hebrew has its places from the right") {
    const std::filesystem::path root = AssetRoot(), hebrew = root / "tvOS/System/Library/Fonts/Core/SFHebrew.ttf";
    std::error_code ignored;
    if (root.empty() || !std::filesystem::is_regular_file(hebrew, ignored)) {
        Unverified() << "NOT VERIFIED: the assets hold no SFHebrew.ttf\n";
        return;
    }
    const std::string alef = "\xD7\x90", bet = "\xD7\x91", text = "ab" + alef + bet;
    const auto measured = [&] {
        const auto measure = Components::MakeSystemLabelMeasure(AssetFile(Asset::SystemFont({})), nullptr);
        REQUIRE(measure != nullptr);
        return std::pair(measure->CaretOffsets(alef + bet, 13.0, 1.0).back(), measure->Places(text, 13.0));
    };
    const double without = measured().first;
    Text::UseScripts({{Text::CascadeFont::Hebrew, hebrew}});
    const auto [with, line] = measured();
    Text::UseScripts({});
    CHECK(with != without);
    CHECK(measured().first == without);
    REQUIRE(line.characters.size() == 4);
    CHECK_FALSE(line.rightToLeft);
    CHECK(line.characters[2].from == 4);
    CHECK(line.characters[2].rightToLeft);
    CHECK(line.characters[3].from == 2);
    CHECK(line.characters[3].to == 4);
    CHECK(Components::CaretPlace(line, 2) == line.width);
    CHECK(Components::LinePlaces(measured().second).characters.size() == 4);
}
