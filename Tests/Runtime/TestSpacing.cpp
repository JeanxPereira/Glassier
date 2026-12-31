// Spacing.distanceToSuccessorView(along:layoutDirection:preferring:) (SwiftUICore 0x190d28038, 26B131) against Apple's own
// code run by `re judge`: Glassier-Evidence\Tools\Runtime\StackLayoutCases.py writes the cases into
// GlassierReferences\SwiftUICore\Spacing\Distance.txt (gitignored); without them the case test prints NOT VERIFIED and fails.

#include <Glassier/Runtime/Spacing.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Runtime;

namespace {

SpacingCategory Named(const std::string& name) {
    static const std::map<std::string, SpacingCategory> names = {
        {"default", SpacingCategory::Default()},          {"edgeBelowText", SpacingCategory::EdgeBelowText()},
        {"edgeAboveText", SpacingCategory::EdgeAboveText()}, {"edgeLeftText", SpacingCategory::EdgeLeftText()},
        {"edgeRightText", SpacingCategory::EdgeRightText()}, {"a", SpacingCategory::Make(1)},
        {"b", SpacingCategory::Make(2)}};
    return names.at(name);
}

} // namespace

TEST_CASE("Spacing: two leaves name nothing in common, so the caller's default (8) applies") {
    const Spacing leaf = Spacing::Leaf();
    CHECK_FALSE(leaf.DistanceToSuccessorView(Axis::Horizontal, LayoutDirection::LeftToRight, leaf).has_value());
    CHECK(DefaultSpacing(Axis::Horizontal) == 8.0);
    CHECK(DefaultSpacing(Axis::Vertical) == 8.0);
}

TEST_CASE("Spacing: incorporate keeps the larger distance on the edges asked for") {
    Spacing s = Spacing::Empty();
    s.Set(SpacingCategory::Make(1), AbsoluteEdge::Left, 4.0);
    Spacing other = Spacing::Empty();
    other.Set(SpacingCategory::Make(1), AbsoluteEdge::Left, 3.0);
    other.Set(SpacingCategory::Make(1), AbsoluteEdge::Top, 6.0);
    other.Set(SpacingCategory::Make(2), AbsoluteEdge::Right, 2.0);
    s.Incorporate(ToAbsolute(EdgeSet::Leading | EdgeSet::Top, LayoutDirection::LeftToRight), other);
    CHECK(s.Find(SpacingCategory::Make(1), AbsoluteEdge::Left) == 4.0);
    CHECK(s.Find(SpacingCategory::Make(1), AbsoluteEdge::Top) == 6.0);
    CHECK_FALSE(s.Find(SpacingCategory::Make(2), AbsoluteEdge::Right).has_value());
    CHECK(ToAbsolute(EdgeSet::Leading, LayoutDirection::RightToLeft).bits == 8);
}

TEST_CASE("Spacing: distance to the successor equals Apple's, case by case") {
    const auto path = AppleResource("SwiftUICore/Spacing/Distance.txt");
    if (path.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/Spacing/Distance.txt is absent\n";
        return;
    }
    std::ifstream in(path);
    std::string line, name, expected;
    int axis = 0, direction = 0, cases = 0;
    Spacing before, after;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream words(line);
        std::string tag;
        words >> tag;
        if (tag == "case") {
            words >> name >> axis >> direction >> expected;
            before = Spacing::Empty();
            after = Spacing::Empty();
        } else if (tag == "self" || tag == "next") {
            std::string category, bits;
            int edge = 0;
            words >> category >> edge >> bits;
            (tag == "self" ? before : after).Set(Named(category), static_cast<AbsoluteEdge>(edge), FromBits(bits));
        } else if (tag == "end") {
            CAPTURE(name);
            const auto got = before.DistanceToSuccessorView(static_cast<Axis>(axis), static_cast<LayoutDirection>(direction), after);
            if (expected == "nil") {
                CHECK_FALSE(got.has_value());
            } else {
                REQUIRE(got.has_value());
                CHECK(std::bit_cast<std::uint64_t>(*got) == std::bit_cast<std::uint64_t>(FromBits(expected)));
            }
            ++cases;
        }
    }
    CHECK(cases == 22);
}
