#include <Glassier/Components/FontPanel.h>
#include <Glassier/Text/Fonts.h>

#include <doctest/doctest.h>

using namespace Glassier::Text;

namespace {

//@own: a family of three weights, one of them slanted too, and another of one face
InstalledFonts Few() {
    const auto face = [](const char* family, const char* style, const char* name, int weight, bool italic) { return InstalledFont{family, style, name, std::string(family) + " " + style, name, weight, italic}; };
    return {face("Letters", "Light", "Letters-Light", 300, false), face("Letters", "Regular", "Letters-Regular", 400, false), face("Letters", "Italic", "Letters-Italic", 400, true),
            face("Letters", "Bold", "Letters-Bold", 700, false), face("Signs", "Black", "Signs-Black", 900, false)};
}
//@own: the PostScript name of the match
std::string Match(const char* name, FontWeight weight = FontWeight::Regular, bool italic = false) {
    const InstalledFonts fonts = Few();
    const InstalledFont* const font = MatchFont(fonts, name, weight, italic);
    return font ? font->name : "";
}

} // namespace

TEST_CASE("Fonts: a family gives its nearest weight, and its slant where it has one") {
    CHECK(Match("Letters") == "Letters-Regular");
    CHECK(Match("Letters", FontWeight::Medium) == "Letters-Regular");
    CHECK(Match("Letters", FontWeight::Semibold) == "Letters-Bold");
    CHECK(Match("Letters", FontWeight::Ultralight) == "Letters-Light");
    CHECK(Match("Letters", FontWeight::Bold, true) == "Letters-Italic");
    CHECK(Match("Signs", FontWeight::Light, true) == "Signs-Black");
}

TEST_CASE("Fonts: a face's own name is that face, until another weight or slant is asked of it") {
    CHECK(Match("Letters-Bold") == "Letters-Bold");
    CHECK(Match("Letters Bold") == "Letters-Bold");
    CHECK(Match("Letters-Bold", FontWeight::Light) == "Letters-Light");
    CHECK(Match("Letters-Regular", FontWeight::Regular, true) == "Letters-Italic");
    CHECK(Match("Nothing").empty());
}

TEST_CASE("Fonts: a name has one number") {
    CHECK(FontNamed("") == CustomFont::None);
    const CustomFont one = FontNamed("Letters"), other = FontNamed("Signs");
    CHECK(one != other);
    CHECK(FontNamed("Letters") == one);
    CHECK(NameOf(one) == "Letters");
    CHECK(NameOf(CustomFont::None).empty());
}

TEST_CASE("FontOf: a face is told by its family, or by its own name where another of the family has its weight and slant") {
    InstalledFonts fonts = Few();
    using Glassier::Components::FontOf;
    const auto bold = FontOf(fonts, fonts[3], 20.0);
    CHECK(NameOf(bold.face.custom) == "Letters");
    CHECK(bold.face.weight == FontWeight::Bold);
    CHECK(bold.pointSize == 20.0);
    InstalledFont narrow = fonts[3];
    narrow.style = "Narrow Bold", narrow.name = "Letters-NarrowBold", narrow.fullName = "Letters Narrow Bold";
    fonts.push_back(narrow);
    CHECK(NameOf(FontOf(fonts, narrow, 20.0).face.custom) == "Letters-NarrowBold");
}
