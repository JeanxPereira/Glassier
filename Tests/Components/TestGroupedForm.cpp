#include <Glassier/Components/GroupedForm.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Text.h>

#include <memory>
#include <string>

namespace {

// Ten points a byte, 16 high.
class TenPerByte final : public LabelMeasure {
public:
    Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override { return {10.0 * static_cast<double>(utf8.size()), 16.0}; }
};

// A value 60 x 24.
Runtime::Element Value() {
    Runtime::LeafOptions leaf;
    leaf.kind = "Value";
    leaf.sizing = [](const Runtime::ProposedSize&) { return Size{60.0, 24.0}; };
    return Runtime::Leaf(std::move(leaf));
}

Runtime::DrawList Draw(Runtime::Element form, double width, Appearance appearance = Appearance::Light) {
    Runtime::Graph graph(std::move(form).Environment<LabelMeasureKey>(std::make_shared<TenPerByte>()).Environment<AppearanceKey>(appearance));
    graph.Update();
    graph.Layout({width, 1000.0});
    return graph.Draw();
}

const Runtime::DrawItem* First(const Runtime::DrawList& list, const std::string& kind, int skip = 0) {
    for (const Runtime::DrawItem& item : list)
        if (item.kind == kind && skip-- == 0) return &item;
    return nullptr;
}

} // namespace

TEST_CASE("the grouped Form as views: a section's header above its box, the box around its rows, 20 in") {
    const Runtime::DrawList list = Draw(GroupedFormView({FormSection("Look", {FormRow("Mode", Value()), FormRow("Size", Value())})}), 400.0);
    // The header's text at the column's leading edge, 10 in, semibold, at the top.
    const Runtime::DrawItem* header = First(list, TextKind);
    REQUIRE(header != nullptr);
    CHECK(header->frame.x == doctest::Approx(30.0));
    CHECK(header->frame.y == doctest::Approx(20.0));
    CHECK(static_cast<const TextDrawing*>(header->payload.get())->face.weight == Text::FontWeight::Semibold);
    // The box 10 under the header's 16, without a header or divider of its own.
    const Runtime::DrawItem* box = First(list, FormBoxKind);
    REQUIRE(box != nullptr);
    CHECK(box->frame.x == doctest::Approx(20.0));
    CHECK(box->frame.y == doctest::Approx(46.0));
    CHECK(box->frame.width == doctest::Approx(360.0));
    // Two rows of 24 + 20 and the divider between them.
    CHECK(box->frame.height == doctest::Approx(44.0 + 1.0 + 44.0));
    const Runtime::DrawItem* divider = First(list, FormDividerKind);
    REQUIRE(divider != nullptr);
    CHECK(divider->frame.x == doctest::Approx(30.0));
    CHECK(divider->frame.y == doctest::Approx(46.0 + 44.0));
    CHECK(divider->frame.width == doctest::Approx(340.0));
    CHECK(divider->frame.height == doctest::Approx(1.0));
    CHECK(First(list, FormDividerKind, 1) == nullptr);
    // The label at the cell's top-leading corner, 10 in.
    const Runtime::DrawItem* label = First(list, TextKind, 1);
    REQUIRE(label != nullptr);
    CHECK(label->frame.x == doctest::Approx(30.0));
    CHECK(label->frame.y == doctest::Approx(46.0 + 10.0));
    // The value right-aligned, its trailing edge at the cell's content edge (400 - 20 - 10), and at the top (no baselines).
    const Runtime::DrawItem* value = First(list, "Value");
    REQUIRE(value != nullptr);
    CHECK(value->frame.x == doctest::Approx(400.0 - 20.0 - 10.0 - 60.0));
    CHECK(value->frame.y == doctest::Approx(46.0 + 10.0));
}

TEST_CASE("the grouped Form as views: a later section's header 10 + 20 under the box above") {
    const Runtime::DrawList list = Draw(GroupedFormView({FormSection("Look", {FormRow("Mode", Value())}), FormSection("Feel", {FormRow("Size", Value())})}), 400.0);
    const Runtime::DrawItem* box = First(list, FormBoxKind);
    REQUIRE(box != nullptr);
    const double bottom = box->frame.y + box->frame.height;
    const Runtime::DrawItem* header = First(list, TextKind, 2);
    REQUIRE(header != nullptr);
    CHECK(header->frame.y == doctest::Approx(bottom + 10.0 + 20.0));
    const Runtime::DrawItem* next = First(list, FormBoxKind, 1);
    REQUIRE(next != nullptr);
    CHECK(next->frame.y == doctest::Approx(header->frame.y + 16.0 + 10.0));
}

namespace {

// Ten points a byte, 16 high, its baseline 12 below the top.
class WithAscent final : public LabelMeasure {
public:
    Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override { return {10.0 * static_cast<double>(utf8.size()), 16.0}; }
    std::optional<double> Ascent(double, bool) const override { return 12.0; }
};

// A value `height` high with its first text baseline `baseline` below the top.
Runtime::Element BaselineValue(double height, double baseline) {
    Runtime::LeafOptions leaf;
    leaf.kind = "Value";
    leaf.sizing = [height](const Runtime::ProposedSize&) { return Size{60.0, height}; };
    leaf.explicitAlignment = [baseline](Runtime::AlignmentKey key, Size) -> std::optional<double> {
        if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline)) return baseline;
        return std::nullopt;
    };
    return Runtime::Leaf(std::move(leaf));
}

Runtime::DrawList DrawWithAscent(Runtime::Element form, double width) {
    Runtime::Graph graph(std::move(form).Environment<LabelMeasureKey>(std::make_shared<WithAscent>()));
    graph.Update();
    graph.Layout({width, 1000.0});
    return graph.Draw();
}

} // namespace

TEST_CASE("the grouped Form's row: a value whose baseline is below the label's is lined up on it") {
    // Label 16 high, baseline 12; value 10 high, baseline 5: it moves down 7, the row is 7 + 10 = 17 high.
    const Runtime::DrawList list = DrawWithAscent(GroupedFormView({FormSection(std::nullopt, {FormRow("Mode", BaselineValue(10.0, 5.0))})}), 400.0);
    const Runtime::DrawItem* label = First(list, TextKind);
    const Runtime::DrawItem* value = First(list, "Value");
    REQUIRE(label != nullptr);
    REQUIRE(value != nullptr);
    CHECK(label->frame.y == doctest::Approx(30.0));
    CHECK(value->frame.y == doctest::Approx(30.0 + 7.0));
    CHECK(value->frame.x == doctest::Approx(310.0));
    const Runtime::DrawItem* box = First(list, FormBoxKind);
    REQUIRE(box != nullptr);
    CHECK(box->frame.height == doctest::Approx(10.0 + 17.0 + 10.0));
}

TEST_CASE("the grouped Form's row: a value whose baseline is a little above the label's moves up, a far one is put at the top") {
    // Baseline 15 in 24: -3, kept (above -5 is not reached): the value starts 3 above the top, the row is 21 high.
    const Runtime::DrawList near = DrawWithAscent(GroupedFormView({FormSection(std::nullopt, {FormRow("Mode", BaselineValue(24.0, 15.0))})}), 400.0);
    CHECK(First(near, "Value")->frame.y == doctest::Approx(30.0 - 3.0));
    CHECK(First(near, FormBoxKind)->frame.height == doctest::Approx(10.0 + 21.0 + 10.0));
    // Baseline 20 in 24: -8 is below -5, so 0.
    const Runtime::DrawList far = DrawWithAscent(GroupedFormView({FormSection(std::nullopt, {FormRow("Mode", BaselineValue(24.0, 20.0))})}), 400.0);
    CHECK(First(far, "Value")->frame.y == doctest::Approx(30.0));
    CHECK(First(far, FormBoxKind)->frame.height == doctest::Approx(10.0 + 24.0 + 10.0));
}

TEST_CASE("the grouped Form's row: a value without a baseline has its middle on the middle of the label's first line") {
    const Runtime::DrawList list = DrawWithAscent(GroupedFormView({FormSection(std::nullopt, {FormRow("Mode", Value())})}), 400.0);
    CHECK(First(list, "Value")->frame.y == doctest::Approx(30.0 + 8.0 - 12.0));   // 24 high beside a line of 16
}
