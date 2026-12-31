// Needs the CoreGlyphs catalog under Assets (GlassierSymbolAssetTests' main prints NOT VERIFIED and exits 2 without it).
// The oracle is the hand decode of the regular master in Notes\CoreUI\SymbolGlyph.md ("BVG nibble coding").
#define DOCTEST_CONFIG_IMPLEMENT
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/Outline.h>

#include "Symbol/Bvg.h"
#include <Glassier/Symbol/SymbolCatalog.h>
#include <Glassier/Asset/Locations.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
#include "../../AppleResources.h"

using namespace Glassier::Symbol;

namespace {

bool CatalogPresent() {
    return std::filesystem::exists(Glassier::Asset::CoreGlyphsBundle(AssetRoot()) / "Contents/Resources/Assets.car");
}

const SymbolOutline& Globe() {
    static const SymbolOutline outline = [] {
        SymbolOutline loaded;
        std::string error;
        REQUIRE_MESSAGE(LoadSymbol(AssetRoot(), "globe", &loaded, &error), error);
        return loaded;
    }();
    return outline;
}

const OutlineMaster& Master(int weight) {
    const OutlineMaster* master = Globe().Master(weight);
    REQUIRE(master != nullptr);
    return *master;
}

// The relative command text of the note, integrated to absolute units with the SVG rules (a close returns to the
// start of the subpath, a run is split into one command per segment): independent of the decoder.
std::vector<PathCommand> Integrate(const std::string& text) {
    std::vector<PathCommand> out;
    std::vector<std::string> words;
    {
        std::string word;
        for (const char c : text + " ") {
            if (c == ' ') {
                if (!word.empty()) words.push_back(word);
                word.clear();
            } else {
                word += c;
            }
        }
    }
    double cx = 0, cy = 0, sx = 0, sy = 0;
    size_t i = 0;
    while (i < words.size()) {
        const char letter = words[i][0];
        ++i;
        const char upper = static_cast<char>(std::toupper(letter));
        const bool relative = std::islower(static_cast<unsigned char>(letter)) != 0;
        if (upper == 'Z') {
            out.push_back({'Z', {}});
            cx = sx;
            cy = sy;
            continue;
        }
        const size_t arity = upper == 'C' ? 6 : upper == 'S' ? 4 : (upper == 'H' || upper == 'V') ? 1 : 2;
        std::vector<double> values;
        while (i < words.size() && !std::isalpha(static_cast<unsigned char>(words[i][0]))) values.push_back(std::stod(words[i++]));
        REQUIRE(values.size() % arity == 0);
        for (size_t at = 0; at < values.size(); at += arity) {
            PathCommand command{upper, {}};
            for (size_t k = 0; k < arity; ++k) {
                double v = values[at + k];
                if (relative) v += upper == 'H' ? cx : upper == 'V' ? cy : (k % 2 == 0 ? cx : cy);
                command.values.push_back(v);
            }
            if (upper == 'H') cx = command.values[0];
            else if (upper == 'V') cy = command.values[0];
            else { cx = command.values[arity - 2]; cy = command.values[arity - 1]; }
            if (upper == 'M') { sx = cx; sy = cy; }
            out.push_back(std::move(command));
        }
    }
    return out;
}

// Compares the first expected.size() decoded commands of a path, mapped from units to canvas through the group matrix.
void CheckPrefix(const OutlineGroup& group, const OutlinePath& path, const std::vector<PathCommand>& expected) {
    REQUIRE(path.commands.size() >= expected.size());
    for (size_t n = 0; n < expected.size(); ++n) {
        const PathCommand& want = expected[n];
        const PathCommand& got = path.commands[n];
        REQUIRE_MESSAGE(got.letter == want.letter, "command " << n);
        REQUIRE(got.values.size() == want.values.size());
        for (size_t k = 0; k < want.values.size(); ++k) {
            const bool isX = want.letter == 'H' || (want.letter != 'V' && k % 2 == 0);
            const double canvas = isX ? want.values[k] * group.matrix[0] + group.matrix[4]
                                      : want.values[k] * group.matrix[3] + group.matrix[5];
            CHECK_MESSAGE(got.values[k] == doctest::Approx(canvas).epsilon(1e-9).scale(1.0), "command " << n << " value " << k);
        }
    }
}

struct Extent {
    double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
};

Extent ExtentOf(const OutlinePath& path) {
    Extent e;
    for (const PathCommand& command : path.commands) {
        for (size_t k = 0; k < command.values.size(); ++k) {
            const bool isX = command.letter == 'H' || (command.letter != 'V' && k % 2 == 0);
            double& lo = isX ? e.minX : e.minY;
            double& hi = isX ? e.maxX : e.maxY;
            lo = std::min(lo, command.values[k]);
            hi = std::max(hi, command.values[k]);
        }
    }
    return e;
}

float Bits(std::uint32_t word) {
    float value;
    std::memcpy(&value, &word, sizeof value);
    return value;
}

} // namespace

TEST_CASE("globe: the three masters are ultralight, regular and black, each with its viewBox") {
    REQUIRE(Globe().masters.size() == 3);
    CHECK(Globe().name == "globe");
    const struct { int weight; double width, height; } expected[3] = {
        {1, 9.680171, 9.673823}, {4, 10.25146, 10.245112}, {9, 10.917963, 10.917963}};
    for (const auto& want : expected) {
        const OutlineMaster& master = Master(want.weight);
        CHECK(master.viewBox[0] == 0.0);
        CHECK(master.viewBox[1] == 0.0);
        CHECK(master.viewBox[2] == doctest::Approx(want.width).epsilon(1e-12));
        CHECK(master.viewBox[3] == doctest::Approx(want.height).epsilon(1e-12));
    }
}

TEST_CASE("globe: the CoreUI metrics of the three masters") {
    const OutlineMaster& regular = Master(4);
    CHECK(regular.metrics.flags == 7);
    CHECK(regular.metrics.standardPointSize == 13);
    CHECK(regular.metrics.baseline == 0.53955048322677612f);
    CHECK(regular.metrics.capline == 9.1596698760986328f);
    CHECK(regular.metrics.templateVersion == 7.0f);
    CHECK(regular.metrics.insetLeft == Bits(0x3f637ff8));
    CHECK(regular.metrics.insetBottom == Bits(0x3f638000));
    CHECK(regular.metrics.insetRight == Bits(0x3f63865d));
    CHECK(regular.metrics.insetTop == Bits(0x3f638000));
    REQUIRE(regular.metrics.vectorSizes.size() == 3);
    CHECK(regular.metrics.vectorSizes[0] == std::make_pair(0u, 11u));
    CHECK(regular.metrics.vectorSizes[1] == std::make_pair(1u, 13u));
    CHECK(regular.metrics.vectorSizes[2] == std::make_pair(2u, 17u));
    CHECK(Master(1).metrics.baseline == 0.25390613079071045f);
    CHECK(Master(1).metrics.insetRight == Bits(0x3f6379d5));
    CHECK(Master(1).metrics.vectorSizes.empty());
    CHECK(Master(9).metrics.baseline == 0.8759760856628418f);
    CHECK(Master(9).metrics.insetRight == Bits(0x3f63a058));
    CHECK(Master(9).metrics.vectorSizes.empty());
}

TEST_CASE("globe: one group s with the matrix of the note and three layer paths per master") {
    for (const int weight : {1, 4, 9}) {
        const OutlineMaster& master = Master(weight);
        REQUIRE(master.groups.size() == 1);
        const OutlineGroup& group = master.groups[0];
        CHECK(group.id == "s");
        CHECK(group.matrix[0] == 0.00634765);
        CHECK(group.matrix[1] == 0.0);
        CHECK(group.matrix[2] == 0.0);
        CHECK(group.matrix[3] == 0.00634765);
        CHECK(group.matrix[4] == -0.888671);
        REQUIRE(group.paths.size() == 3);
        for (int layer = 0; layer < 3; ++layer) {
            const OutlinePath& path = group.paths[layer];
            REQUIRE(path.classes.size() == 3);
            CHECK(path.classes[0] == ".monochrome-" + std::to_string(layer));
            CHECK(path.classes[1] == ".multicolor-" + std::to_string(layer) + ":tintColor");
            CHECK(path.classes[2] == ".hierarchical-" + std::to_string(layer) + ":primary");
        }
    }
    // The regular master's translation in y is the one the note prints.
    CHECK(Master(4).groups[0].matrix[5] == 9.70556);
}

TEST_CASE("globe: the layer declarations of the note (motion group, layer tag, clear behind)") {
    const OutlineGroup& group = Master(4).groups[0];
    const auto has = [](const OutlinePath& path, const char* key, const char* value) {
        return std::find(path.styles.begin(), path.styles.end(), std::make_pair(std::string(key), std::string(value))) !=
               path.styles.end();
    };
    for (int layer = 0; layer < 3; ++layer) {
        CHECK(has(group.paths[layer], "-sfsymbols-motion-group", "0"));
        CHECK(has(group.paths[layer], "-sfsymbols-layer-tags", "globe"));
        CHECK(has(group.paths[layer], "-sfsymbols-clear-behind", "true") == (layer != 0));
    }
}

TEST_CASE("globe regular: the first commands of the three paths are the note's hand decode") {
    const OutlineGroup& group = Master(4).groups[0];
    CheckPrefix(group, group.paths[0], Integrate(
        "m 947 85 c 446 0 808 -361 808 -807 s -362 -807 -808 -807 c -445 0 -807 361 -807 807 s 362 807 807 807 Z "
        "m 0 -120 c -379 0 -686 -308 -686 -687 s 307 -687 686 -687 687 308 687 687 -308 687 -687 687 Z"));
    CheckPrefix(group, group.paths[1], Integrate(
        "m 947 34 c 224 0 401 -329 401 -754 0 -428 -176 -758 -401 -758 s -400 330 -400 758 c 0 425 176 754 400 754 Z"));
    CheckPrefix(group, group.paths[2], Integrate(
        "m 947 60 c 32 0 58 -26 58 -58 v -1440 c 0 -32 -26 -58 -58 -58 -31 0 -58 26 -58 58 v 1440 c 0 32 27 58 58 58 Z"));
}

// The regular master is inside to rounding. The ultralight and black groups store their y translation with five or six
// significant digits (9.41992, 10.042), so their lowest edge overshoots the viewBox by 3e-6 and 1.3e-5: the catalog's own
// rounding, not the decoder's.
TEST_CASE("globe: every point of every path lies inside its master's viewBox") {
    for (const int weight : {1, 4, 9}) {
        const double slack = weight == 4 ? 1e-9 : 2e-5;
        const OutlineMaster& master = Master(weight);
        for (const OutlineGroup& group : master.groups) {
            for (const OutlinePath& path : group.paths) {
                const Extent e = ExtentOf(path);
                CHECK(e.minX >= master.viewBox[0] - slack);
                CHECK(e.minY >= master.viewBox[1] - slack);
                CHECK(e.maxX <= master.viewBox[0] + master.viewBox[2] + slack);
                CHECK(e.maxY <= master.viewBox[1] + master.viewBox[3] + slack);
            }
        }
    }
}

TEST_CASE("globe regular: path 0 spans 0 to 10.25145 by 0 to 10.24511, the outer circle touching all four sides") {
    const Extent e = ExtentOf(Master(4).groups[0].paths[0]);
    CHECK(e.minX == doctest::Approx(0.0).epsilon(1e-5).scale(1.0));
    CHECK(e.maxX == doctest::Approx(10.25145).epsilon(1e-6));
    CHECK(e.minY == doctest::Approx(0.0).epsilon(1e-5).scale(1.0));
    CHECK(e.maxY == doctest::Approx(10.24511).epsilon(1e-6));
}

TEST_CASE("globe regular: the extents of paths 1 and 2 are the note's") {
    const OutlineGroup& group = Master(4).groups[0];
    const Extent one = ExtentOf(group.paths[1]);
    CHECK(one.minX == doctest::Approx(2.58349).epsilon(1e-6));
    CHECK(one.maxX == doctest::Approx(7.66796).epsilon(1e-6));
    CHECK(one.minY == doctest::Approx(0.32373).epsilon(1e-5));
    CHECK(one.maxY == doctest::Approx(9.92138).epsilon(1e-6));
    const Extent two = ExtentOf(group.paths[2]);
    CHECK(two.minX == doctest::Approx(0.31103).epsilon(1e-5));
    CHECK(two.maxX == doctest::Approx(10.06103).epsilon(1e-6));
    CHECK(two.minY == doctest::Approx(0.20948).epsilon(1e-5));
    CHECK(two.maxY == doctest::Approx(10.08642).epsilon(1e-6));
}

// The encoder writes a smooth S where the control point mirrors, and that differs between masters (the regular path 0 has S
// where the black one has C), so the decoded letters are not the same across masters. Once every S is a C, H and V are an L
// and T is a Q, the structure is identical and a point-wise mix is defined.
std::string Structure(const OutlinePath& path) {
    std::string letters;
    for (const PathCommand& command : path.commands) {
        switch (command.letter) {
            case 'S': letters += 'C'; break;
            case 'H': case 'V': letters += 'L'; break;
            case 'T': letters += 'Q'; break;
            default: letters += command.letter;
        }
    }
    return letters;
}

TEST_CASE("globe: the masters differ in S against C, and agree once the smooth commands are expanded") {
    const OutlineGroup& regular = Master(4).groups[0];
    bool differ = false;
    for (const int weight : {1, 9}) {
        const OutlineGroup& other = Master(weight).groups[0];
        for (size_t p = 0; p < 3; ++p) {
            REQUIRE(other.paths[p].commands.size() == regular.paths[p].commands.size());
            CHECK(Structure(other.paths[p]) == Structure(regular.paths[p]));
            for (size_t c = 0; c < regular.paths[p].commands.size(); ++c) {
                differ = differ || other.paths[p].commands[c].letter != regular.paths[p].commands[c].letter;
            }
        }
    }
    CHECK(differ);
}

// The interpolation against the note's numbers (Notes\CoreUI\SymbolGlyph.md, "Hand proof, path 0, first point" and the canvas row), on
// the three extracted masters.
TEST_CASE("glyph mix: the first point of path 0 and the canvas of the extracted masters are the note's") {
    Glassier::Symbol::MixedGlyph glyph;
    std::string error;
    REQUIRE_MESSAGE(Glassier::Symbol::MixGlyph(Globe(), Glassier::Symbol::LargeRegularScalars, &glyph, &error), error);
    REQUIRE(glyph.layers.size() == 3);
    REQUIRE_FALSE(glyph.layers[0].path.points.empty());
    // (8.2628751295, 16.5257580355): the outline's coordinates carry 12 digits, the note's the unit arithmetic.
    CHECK(glyph.layers[0].path.points[0].x == doctest::Approx(8.2628751295).epsilon(1e-9));
    CHECK(glyph.layers[0].path.points[0].y == doctest::Approx(16.5257580355).epsilon(1e-9));
    CHECK(glyph.canvasWidth == doctest::Approx(16.5362131807).epsilon(1e-9));
    CHECK(glyph.canvasHeight == doctest::Approx(16.5257580247).epsilon(1e-9));
    CHECK_FALSE(glyph.layers[0].clearBehind);
    CHECK(glyph.layers[1].clearBehind);
    CHECK(glyph.layers[2].clearBehind);
}

// The mixed points lie inside the mixed canvas (the three paths of the note's extents check, scaled), within the digits of the matrix strings.
TEST_CASE("glyph mix: every mixed point is inside the mixed canvas") {
    Glassier::Symbol::MixedGlyph glyph;
    std::string error;
    REQUIRE_MESSAGE(Glassier::Symbol::MixGlyph(Globe(), Glassier::Symbol::LargeRegularScalars, &glyph, &error), error);
    for (const Glassier::Symbol::GlyphLayer& layer : glyph.layers) {
        for (const Glassier::Point& p : layer.path.points) {
            CHECK(p.x >= -1e-4);
            CHECK(p.y >= -1e-4);
            CHECK(p.x <= glyph.canvasWidth + 1e-4);
            CHECK(p.y <= glyph.canvasHeight + 1e-4);
        }
    }
}

// The three masters agree in elements once S is a cubic: each layer mixes (the check the mutator asserts), element counts per layer.
TEST_CASE("glyph mix: the masters' layers have equal element counts after normalization") {
    for (std::size_t layer = 0; layer < 3; ++layer) {
        std::size_t kinds = 0;
        for (const int weight : {1, 4, 9}) {
            Glassier::Symbol::GlyphPath path;
            std::string error;
            REQUIRE_MESSAGE(Glassier::Symbol::Normalize(Master(weight).groups[0].paths[layer], &path, &error), error);
            if (weight == 1) kinds = path.kinds.size();
            CHECK(path.kinds.size() == kinds);
        }
    }
}

int main(int argc, char** argv) {
    if (!CatalogPresent()) {
        std::cout << "NOT VERIFIED: the CoreGlyphs catalog is absent under Assets; run ExtractApple from the repository root\n";
        return 2;
    }
    doctest::Context context(argc, argv);
    return context.run();
}
