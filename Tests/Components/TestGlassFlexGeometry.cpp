// How the interactive flex reaches a glass entry's shape (SwiftUICore 26B131, Components\GlassFlexGeometry.h): the matrix
// GlassEffectContextResolvedData.resolvedPaths applies to the path of each entry, and FixedRoundedRect.applying. Both are checked
// against Apple's code run by `re judge` (CoreGraphics CGAffineTransformConcat, SwiftUICore FixedRoundedRect.applying):
// Glassier-Evidence's Tools\Glass\FlexGeometryCases.py writes GlassierReferences\SwiftUICore\FlexGeometry (gitignored); without it
// those cases print NOT VERIFIED and fail.

#include <Glassier/Components/GlassFlexGeometry.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using Glassier::Material::SdfEffect::FixedRoundedRect;

namespace {

std::uint64_t Hex(const std::string& text) {
    return std::stoull(text, nullptr, 16);
}

} // namespace

TEST_CASE("GlassFlexGeometry: the path matrix against CGAffineTransformConcat, bit for bit") {
    const auto file = AppleResource("SwiftUICore/FlexGeometry/PathMatrix.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/FlexGeometry/PathMatrix.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        GlassFlexTransform flex;
        Rect frame;
        Point anchor;
        std::string a, b, c, d, tx, ty;
        fields >> flex.scaleX >> flex.scaleY >> flex.translateX >> flex.translateY >> frame.x >> frame.y >> frame.width >> frame.height >>
            anchor.x >> anchor.y >> a >> b >> c >> d >> tx >> ty;
        const GlassFlexMatrix matrix = GlassFlexPathMatrix(flex, frame, anchor);
        INFO(line);
        CHECK(Bits(matrix.a) == Hex(a));
        CHECK(Bits(matrix.b) == Hex(b));
        CHECK(Bits(matrix.c) == Hex(c));
        CHECK(Bits(matrix.d) == Hex(d));
        CHECK(Bits(matrix.tx) == Hex(tx));
        CHECK(Bits(matrix.ty) == Hex(ty));
        ++cases;
    }
    CHECK(cases == 28);
}

TEST_CASE("GlassFlexGeometry: FixedRoundedRect.applying against Apple's function, bit for bit") {
    const auto file = AppleResource("SwiftUICore/FlexGeometry/RoundedRectApplying.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/FlexGeometry/RoundedRectApplying.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        FixedRoundedRect path;
        int kind = 0, style = 0;
        GlassFlexMatrix matrix;
        std::string arrow, x, y, w, h, cw, ch;
        int resultKind = 0, resultStyle = 0;
        fields >> path.x >> path.y >> path.width >> path.height >> path.cornerWidth >> path.cornerHeight >> kind >> style >> matrix.a >>
            matrix.d >> matrix.tx >> matrix.ty >> arrow >> x >> y >> w >> h >> cw >> ch >> resultKind >> resultStyle;
        path.kind = static_cast<std::uint8_t>(kind);
        path.style = static_cast<std::uint8_t>(style);
        const std::optional<FixedRoundedRect> result = GlassFlexApplyToRoundedRect(path, matrix);
        INFO(line);
        REQUIRE(result.has_value());
        CHECK(Bits(result->x) == Hex(x));
        CHECK(Bits(result->y) == Hex(y));
        CHECK(Bits(result->width) == Hex(w));
        CHECK(Bits(result->height) == Hex(h));
        CHECK(Bits(result->cornerWidth) == Hex(cw));
        CHECK(Bits(result->cornerHeight) == Hex(ch));
        CHECK(result->kind == resultKind);
        CHECK(result->style == resultStyle);
        ++cases;
    }
    CHECK(cases == 112);
}

TEST_CASE("GlassFlexGeometry: the identity flex gives the identity matrix, whatever the frame") {
    for (const Rect frame : {Rect{0.0, 0.0, 52.0, 28.0}, Rect{231.5, 460.25, 100.0, 44.0}, Rect{-3.0, 7.0, 14.0, 14.0}}) {
        const GlassFlexMatrix matrix = GlassFlexPathMatrix({}, frame);
        INFO(frame.x << " " << frame.y);
        CHECK(GlassFlexMatrixIsIdentity(matrix));
    }
}

TEST_CASE("GlassFlexGeometry: a scale about the frame's centre keeps the centre, a translation moves it") {
    const Rect frame{40.0, 30.0, 52.0, 28.0};
    const GlassFlexMatrix lift = GlassFlexPathMatrix({1.05, 1.05, 0.0, 0.0}, frame);
    const Rect lifted = GlassFlexApplyToRect(frame, lift);
    CHECK(lifted.width == doctest::Approx(52.0 * 1.05));
    CHECK(lifted.height == doctest::Approx(28.0 * 1.05));
    CHECK(lifted.x + lifted.width / 2.0 == doctest::Approx(66.0));
    CHECK(lifted.y + lifted.height / 2.0 == doctest::Approx(44.0));
    const Rect moved = GlassFlexApplyToRect(frame, GlassFlexPathMatrix({1.0, 1.0, 0.4, -0.2}, frame));
    CHECK(moved.x == doctest::Approx(40.4));
    CHECK(moved.y == doctest::Approx(29.8));
    CHECK(moved.width == doctest::Approx(52.0));
    CHECK(moved.height == doctest::Approx(28.0));
}

TEST_CASE("GlassFlexGeometry: a capsule lifted stays a capsule; a stretch makes its corners elliptical") {
    FixedRoundedRect capsule;
    capsule.x = 10.0, capsule.y = 20.0, capsule.width = 100.0, capsule.height = 28.0;
    capsule.cornerWidth = 14.0;
    capsule.kind = 0;
    capsule.style = 1;
    const Rect frame{10.0, 20.0, 100.0, 28.0};
    const std::optional<FixedRoundedRect> lifted = GlassFlexApplyToRoundedRect(capsule, GlassFlexPathMatrix({1.025, 1.025, 0.0, 0.0}, frame));
    REQUIRE(lifted.has_value());
    CHECK(lifted->kind == 0);
    CHECK(lifted->style == 1);
    CHECK(lifted->cornerWidth == doctest::Approx(14.0 * 1.025));
    CHECK(lifted->cornerHeight == 0.0);
    CHECK(lifted->height == doctest::Approx(28.0 * 1.025));
    const std::optional<FixedRoundedRect> stretched =
        GlassFlexApplyToRoundedRect(capsule, GlassFlexPathMatrix({1.05, 1.0, 0.0, 0.0}, frame));
    REQUIRE(stretched.has_value());
    CHECK(stretched->kind == 1);
    CHECK(stretched->cornerWidth == doctest::Approx(14.0 * 1.05));
    CHECK(stretched->cornerHeight == doctest::Approx(14.0));
}

TEST_CASE("GlassFlexGeometry: a matrix with rotation gives nil, kind 2 is not read") {
    FixedRoundedRect path;
    path.width = 10.0, path.height = 10.0, path.cornerWidth = 2.0;
    GlassFlexMatrix rotated;
    rotated.a = 0.9, rotated.b = 0.1, rotated.c = -0.1, rotated.d = 0.9;
    CHECK_FALSE(GlassFlexApplyToRoundedRect(path, rotated).has_value());
    path.kind = 2;
    CHECK_THROWS_AS(GlassFlexApplyToRoundedRect(path, {}), std::logic_error);
}
