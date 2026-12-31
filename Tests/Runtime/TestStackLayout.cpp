// SwiftUI's stack layout (StackLayout in SwiftUICore, 26B131) as Glassier ports it. proposalWhenPlacing is checked against
// Apple's code run by `re judge` (Glassier-Evidence\Tools\Runtime\StackLayoutCases.py writes
// GlassierReferences\SwiftUICore\StackLayout\ProposalWhenPlacing.txt, gitignored; without it that test prints NOT VERIFIED and
// passes). The rest reaches AttributeGraph (each child is asked through AGGraphGetInputValue), which the judge does not run:
// those expectations are worked out by hand from the reading (Notes\SwiftUICore\StackLayout.md in Glassier-Evidence) on
// children whose answers are fixed here.

#include <Glassier/Runtime/StackLayout.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// A child whose length on each axis is the proposal clamped to [min, max], or `ideal` when the proposal is nil.
struct Box : LayoutChild {
    double minW, idealW, maxW, minH, idealH, maxH, priority = 0.0;
    int asked = 0;
    Box(double w, double h) : minW(w), idealW(w), maxW(w), minH(h), idealH(h), maxH(h) {}
    Box(double w0, double w1, double w2, double h0, double h1, double h2)
        : minW(w0), idealW(w1), maxW(w2), minH(h0), idealH(h1), maxH(h2) {}
    static double Fit(std::optional<double> p, double lo, double ideal, double hi) {
        return p ? std::clamp(*p, lo, hi) : ideal;
    }
    Size SizeThatFits(const ProposedSize& p) override {
        ++asked;
        return {Fit(p.width, minW, idealW, maxW), Fit(p.height, minH, idealH, maxH)};
    }
    double LayoutPriority() override { return priority; }
};

std::vector<LayoutChild*> Pointers(std::vector<Box>& boxes) {
    std::vector<LayoutChild*> out;
    for (auto& b : boxes) out.push_back(&b);
    return out;
}

void CheckRect(const Rect& r, double x, double y, double w, double h) {
    CHECK(r.x == doctest::Approx(x));
    CHECK(r.y == doctest::Approx(y));
    CHECK(r.width == doctest::Approx(w));
    CHECK(r.height == doctest::Approx(h));
}

std::optional<double> Optional(const std::string& text) {
    if (text == "nil") return std::nullopt;
    return std::bit_cast<double>(static_cast<std::uint64_t>(std::stoull(text, nullptr, 16)));
}

bool Same(std::optional<double> a, std::optional<double> b) {
    if (a.has_value() != b.has_value()) return false;
    return !a || std::bit_cast<std::uint64_t>(*a) == std::bit_cast<std::uint64_t>(*b);
}

} // namespace

TEST_CASE("StackLayout: proposalWhenPlacing equals Apple's, case by case") {
    const auto path = AppleResource("SwiftUICore/StackLayout/ProposalWhenPlacing.txt");
    if (path.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/StackLayout/ProposalWhenPlacing.txt is absent\n";
        return;
    }
    std::ifstream in(path);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream words(line);
        int axis = 0;
        std::string vw, vh, pw, ph, arrow, rw, rh;
        words >> axis >> vw >> vh >> pw >> ph >> arrow >> rw >> rh;
        CAPTURE(line);
        const ProposedSize got =
            ProposalWhenPlacing(static_cast<Axis>(axis), {*Optional(vw), *Optional(vh)}, {Optional(pw), Optional(ph)});
        CHECK(Same(got.width, Optional(rw)));
        CHECK(Same(got.height, Optional(rh)));
        ++cases;
    }
    CHECK(cases == 10);
}

TEST_CASE("StackLayout: an HStack of fixed children, centred, 8 apart by default") {
    std::vector<Box> boxes{{50, 20}, {30, 40}};
    StackLayout stack(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Center), std::nullopt);
    stack.Update(Pointers(boxes));
    const Size size = stack.SizeThatFits({});
    CHECK(size.width == 88.0);
    CHECK(size.height == 40.0);
    const auto& frames = stack.PlaceSubviews({10, 100, 88, 40}, {});
    REQUIRE(frames.size() == 2);
    CheckRect(frames[0], 10, 110, 50, 20);
    CheckRect(frames[1], 68, 100, 30, 40);
}

TEST_CASE("StackLayout: a VStack with explicit spacing aligns on the leading edge and the trailing edge") {
    std::vector<Box> boxes{{50, 20}, {30, 40}};
    StackLayout leading(Axis::Vertical, AlignmentKey::Horizontal(HorizontalAlignment::Leading), 4.0);
    leading.Update(Pointers(boxes));
    const Size size = leading.SizeThatFits({});
    CHECK(size.width == 50.0);
    CHECK(size.height == 64.0);
    auto frames = leading.PlaceSubviews({0, 0, 50, 64}, {});
    CheckRect(frames[0], 0, 0, 50, 20);
    CheckRect(frames[1], 0, 24, 30, 40);

    StackLayout trailing(Axis::Vertical, AlignmentKey::Horizontal(HorizontalAlignment::Trailing), 4.0);
    trailing.Update(Pointers(boxes));
    trailing.SizeThatFits({});
    frames = trailing.PlaceSubviews({0, 0, 50, 64}, {});
    CheckRect(frames[0], 0, 0, 50, 20);
    CheckRect(frames[1], 20, 24, 30, 40);
}

TEST_CASE("StackLayout: flexible children share what the fixed ones leave, the least flexible sized first") {
    // 200 wide: spacing 2 x 8 = 16; the fixed 40 is the least flexible and takes 40 of the 184 / 3; the two flexible ones then
    // split the remaining 144.
    std::vector<Box> boxes{{0, 0, kInf, 10, 10, 10}, {40, 10}, {0, 0, kInf, 10, 10, 10}};
    StackLayout stack(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Center), std::nullopt);
    stack.Update(Pointers(boxes));
    const Size size = stack.SizeThatFits({200.0, 50.0});
    CHECK(size.width == 200.0);
    CHECK(size.height == 10.0);
    const auto& frames = stack.PlaceSubviews({0, 0, 200, 10}, {200.0, 50.0});
    CheckRect(frames[0], 0, 0, 72, 10);
    CheckRect(frames[1], 80, 0, 40, 10);
    CheckRect(frames[2], 128, 0, 72, 10);
}

TEST_CASE("StackLayout: a capped child is sized before an unbounded one and keeps its cap") {
    // 100 wide, no spacing: A in [0, 30] is less flexible than B in [0, inf], so A is offered 50 first and takes 30; B gets 70.
    std::vector<Box> boxes{{0, 0, kInf, 5, 5, 5}, {0, 0, 30, 5, 5, 5}};
    StackLayout stack(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Top), 0.0);
    stack.Update(Pointers(boxes));
    stack.SizeThatFits({100.0, std::nullopt});
    const auto& frames = stack.PlaceSubviews({0, 0, 100, 5}, {100.0, std::nullopt});
    CheckRect(frames[0], 0, 0, 70, 5);
    CheckRect(frames[1], 70, 0, 30, 5);
}

TEST_CASE("StackLayout: a higher layout priority is offered the space first, less the lower ones' minimums") {
    // 100 wide, no spacing: B (priority 1) is offered 100 - A's minimum 20 = 80; A gets what is left, 20.
    std::vector<Box> boxes{{20, 20, kInf, 5, 5, 5}, {0, 0, kInf, 5, 5, 5}};
    boxes[1].priority = 1.0;
    StackLayout stack(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Bottom), 0.0);
    stack.Update(Pointers(boxes));
    const Size size = stack.SizeThatFits({100.0, 5.0});
    CHECK(size.width == 100.0);
    const auto& frames = stack.PlaceSubviews({0, 0, 100, 5}, {100.0, 5.0});
    CheckRect(frames[0], 0, 0, 20, 5);
    CheckRect(frames[1], 20, 0, 80, 5);
}

TEST_CASE("StackLayout: a nil, zero or infinite major proposal is passed to every child as it is") {
    std::vector<Box> boxes{{0, 25, kInf, 5, 5, 5}, {10, 10}};
    StackLayout stack(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Center), 0.0);
    stack.Update(Pointers(boxes));
    CHECK(stack.SizeThatFits({}).width == 35.0);
    CHECK(stack.SizeThatFits({0.0, std::nullopt}).width == 10.0);
    CHECK(stack.SizeThatFits({kInf, std::nullopt}).width == kInf);
}

TEST_CASE("StackLayout: the same proposal twice is answered from the last placement") {
    std::vector<Box> boxes{{0, 0, kInf, 5, 5, 5}, {10, 10}};
    StackLayout stack(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Center), std::nullopt);
    stack.Update(Pointers(boxes));
    stack.SizeThatFits({100.0, 20.0});
    const int asked = boxes[0].asked + boxes[1].asked;
    stack.SizeThatFits({100.0, 20.0});
    CHECK(boxes[0].asked + boxes[1].asked == asked);
}

TEST_CASE("StackLayout: a stack's own spacing takes its children's minor edges, the first's leading and the last's trailing") {
    std::vector<Box> none;
    StackLayout empty(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Center), std::nullopt);
    empty.Update(Pointers(none));
    CHECK(empty.GetSpacing().Find(SpacingCategory::Default(), AbsoluteEdge::Left) == 0.0);

    std::vector<Box> boxes{{10, 10}, {10, 10}};
    StackLayout stack(Axis::Horizontal, AlignmentKey::Vertical(VerticalAlignment::Center), std::nullopt);
    stack.Update(Pointers(boxes));
    const Spacing s = stack.GetSpacing();
    CHECK(s.Find(SpacingCategory::EdgeRightText(), AbsoluteEdge::Left) == 0.0);
    CHECK(s.Find(SpacingCategory::EdgeLeftText(), AbsoluteEdge::Right) == 0.0);
    CHECK(s.Find(SpacingCategory::EdgeBelowText(), AbsoluteEdge::Top) == 0.0);
    CHECK(s.Count() == 4);
}

TEST_CASE("StackLayout: alignment guides' default values") {
    CHECK(DefaultAlignmentValue(AlignmentKey::Vertical(VerticalAlignment::Top), {10, 30}) == 0.0);
    CHECK(DefaultAlignmentValue(AlignmentKey::Vertical(VerticalAlignment::Center), {10, 30}) == 15.0);
    CHECK(DefaultAlignmentValue(AlignmentKey::Vertical(VerticalAlignment::Bottom), {10, 30}) == 30.0);
    CHECK(DefaultAlignmentValue(AlignmentKey::Horizontal(HorizontalAlignment::Leading), {10, 30}) == 0.0);
    CHECK(DefaultAlignmentValue(AlignmentKey::Horizontal(HorizontalAlignment::Center), {10, 30}) == 5.0);
    CHECK(DefaultAlignmentValue(AlignmentKey::Horizontal(HorizontalAlignment::Trailing), {10, 30}) == 10.0);
}
