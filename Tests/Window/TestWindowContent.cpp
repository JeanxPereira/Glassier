#include <Glassier/Text/SystemFont.h>
#include <Glassier/Window/Content.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Window;

namespace {

// hhea of SFNS.ttf (Notes/CoreText/SystemFontResolution.md: unitsPerEm 2048, ascent 1980, descent -432, line gap 0), so the body
// text's cell is built without the font file.
TitleCell BodyCell() {
    return MakeTitleCell(Text::MakeLineMetrics(Text::MakeBodyDescription(), 2048, 1980, -432, 0));
}

// "Hello, world!" at 13 pt with the Normal track (Notes/CoreText/SystemFontResolution.md): 75.873535156 pt.
constexpr double HelloAdvance = 75.873535156;

} // namespace

// The metrics round both extents up to the pixel: 75.87 pt is 76 pt at one and at two device pixels per point, the line cell is 16.
TEST_CASE("content: the text size is the advance and the cell rounded up to the pixel grid") {
    const Size at1 = TextSize(HelloAdvance, BodyCell(), 1.0);
    CHECK(at1.width == 76.0);
    CHECK(at1.height == 16.0);
    const Size at2 = TextSize(HelloAdvance, BodyCell(), 2.0);
    CHECK(at2.width == 76.0);
    CHECK(at2.height == 16.0);
    // A width that falls between two device pixels goes up to the next one: 75.1 pt is 150.2 px, 151 px, 75.5 pt.
    CHECK(TextSize(75.1, BodyCell(), 2.0).width == 75.5);
    CHECK(TextSize(75.1, BodyCell(), 1.0).width == 76.0);
}
