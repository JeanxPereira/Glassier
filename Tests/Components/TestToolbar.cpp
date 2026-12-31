// The SwiftUI toolbar (26B131): ToolbarView.body writes the bar context, the control size and the capsule border shape around a
// GlassEffectContainer, and each ToolbarGroup is one ToolbarPlatterView, one interactive glass capsule behind its items. Notes:
// SwiftUICore\ToolbarPlatter26B131.md.

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/Toolbar.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

// A title 7 points a byte wide and 16 high; a symbol as wide and high as its point size.
class IconMeasure final : public LabelMeasure {
public:
    Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override {
        return {7.0 * static_cast<double>(utf8.size()), 16.0};
    }
    std::optional<Size> MeasureSymbol(const std::string&, double pointSize, double, std::vector<std::string>&) const override {
        return Size{pointSize, pointSize};
    }
};

Element Described(Element root) {
    return std::move(root)
        .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle())
        .Environment<LabelMeasureKey>(std::make_shared<IconMeasure>());
}

DrawList Drawn(Element root, Size offered = {400, 100}) {
    Graph graph(Described(std::move(root)));
    graph.Update();
    graph.Layout(offered);
    return graph.Draw();
}

const GlassButtonDrawing& ButtonOf(const DrawItem& item) {
    return *static_cast<const GlassButtonDrawing*>(item.payload.get());
}

std::vector<DrawItem> Buttons(const DrawList& list) {
    std::vector<DrawItem> out;
    for (const DrawItem& item : list)
        if (item.kind == GlassButtonKind) out.push_back(item);
    return out;
}

} // namespace

TEST_CASE("Button: an icon-only label has no title and no spacing; its circle is a square of the label plus the circle's lengths") {
    // TitleAndIconLabelStyle's HStack puts Spacing.defaultValue (8) between the symbol and the title; an empty title is no title.
    const DrawList list = Drawn(std::move(Button("", "square.and.arrow.up")).Environment<ControlSizeKey>(ControlSize::ExtraLarge)
                                    .Environment<ButtonBorderShapeKey>(ButtonBorderShape::Circle()));
    const std::vector<DrawItem> buttons = Buttons(list);
    REQUIRE(buttons.size() == 1);
    const GlassButtonDrawing& drawing = ButtonOf(buttons[0]);
    CHECK(drawing.label.width == 13.0);
    CHECK(drawing.label.height == 16.0); // the empty title keeps its line's height, as it did before
    CHECK(drawing.titleSize.width == 0.0);
    // The circle at extraLarge pads 10 on each side, horizontally and vertically: a 33 x 36 frame, its circle the centred 33 square.
    CHECK(buttons[0].frame.width == 33.0);
    CHECK(buttons[0].frame.height == 36.0);
    const std::vector<GlassButtonPart> parts = GlassButtonParts(drawing, {buttons[0].frame.width, buttons[0].frame.height});
    REQUIRE_FALSE(parts.empty());
    CHECK(parts[0].kind == GlassButtonPart::Kind::Glass);
    CHECK(parts[0].frame.width == 33.0);
    CHECK(parts[0].frame.height == 33.0);
    CHECK(parts[0].frame.y == 1.5);
    CHECK(parts[0].cornerRadius == 16.5);
    for (const GlassButtonPart& part : parts) CHECK(part.kind != GlassButtonPart::Kind::Label);
    // The symbol sits at the circle's lengths from the edge.
    for (const GlassButtonPart& part : parts)
        if (part.kind == GlassButtonPart::Kind::Symbol) CHECK(part.frame.x == 10.0);
}

TEST_CASE("Toolbar: the bar context, the extraLarge control size and the capsule border shape reach the buttons, in one container") {
    const DrawList list = Drawn(Toolbar(ToolbarGroup(Button("", "square.and.arrow.up"), Button("", "ellipsis")),
                                        ToolbarGroup(Button("", "square.on.square"))));
    const std::vector<DrawItem> buttons = Buttons(list);
    REQUIRE(buttons.size() == 3);
    for (const DrawItem& item : buttons) {
        const GlassButtonDrawing& drawing = ButtonOf(item);
        CHECK(drawing.inBar);
        CHECK(drawing.controlSize == ControlSize::ExtraLarge);
        CHECK(drawing.shape == BorderShape::Capsule);
        REQUIRE(drawing.container);
        CHECK(drawing.container->tag == ButtonOf(buttons[0]).container->tag);
        CHECK(drawing.container->spacing == std::nullopt);
    }
    // ToolbarView's HStack has spacing 8 between its groups; ToolbarPlatterView's HStack has none between items.
    CHECK(buttons[1].frame.x == buttons[0].frame.x + buttons[0].frame.width);
    CHECK(buttons[2].frame.x == buttons[1].frame.x + buttons[1].frame.width + 8.0);
}

TEST_CASE("ToolbarPlatters: each group is one interactive glass capsule over its items' frames, in the toolbar's container") {
    const DrawList list = Drawn(Toolbar(ToolbarGroup(Button("", "square.and.arrow.up"), Button("", "ellipsis")),
                                        ToolbarGroup(Button("", "square.on.square"))));
    const std::vector<DrawItem> items = Buttons(list);
    REQUIRE(items.size() == 3);
    const DrawList withPlatters = ToolbarPlatters(list);
    const std::vector<DrawItem> all = Buttons(withPlatters);
    REQUIRE(all.size() == 5);
    // The platters come after the items, so the items keep their indices in the scene.
    for (std::size_t i = 0; i < 3; ++i) CHECK(all[i].frame.x == items[i].frame.x);
    const DrawItem& first = all[3];
    const DrawItem& second = all[4];
    CHECK(first.frame.x == items[0].frame.x);
    CHECK(first.frame.width == items[0].frame.width + items[1].frame.width);
    CHECK(first.frame.height == items[0].frame.height);
    CHECK(second.frame.x == items[2].frame.x);
    CHECK(second.frame.width == items[2].frame.width);
    const GlassButtonDrawing& platter = ButtonOf(first);
    CHECK(platter.platter);
    CHECK(platter.shape == BorderShape::Capsule);
    CHECK(platter.container == ButtonOf(items[0]).container);
    // ToolbarPlatterView.glassConfiguration: Glass.regular.interactive(true), tinted by ToolbarItemTint (none here).
    const std::vector<GlassButtonPart> parts = GlassButtonParts(platter, {first.frame.width, first.frame.height});
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].kind == GlassButtonPart::Kind::Glass);
    CHECK(parts[0].cornerRadius == first.frame.height / 2.0);
    CHECK(parts[0].cornerStyle == CornerStyle::Continuous);
    REQUIRE(parts[0].glass);
    CHECK_FALSE(parts[0].glass->Tint.has_value());
    CHECK(parts[0].flex.has_value());
    // The list is untouched and a list without a group is returned as it is.
    CHECK(list.size() + 2 == withPlatters.size());
    const DrawList plain = Drawn(Button("Back"));
    CHECK(ToolbarPlatters(plain).size() == plain.size());
}

TEST_CASE("ToolbarPlatters: the scene puts the platter and its items' glass in one group, the platter's hit after the items'") {
    const DrawList list = ToolbarPlatters(Drawn(Toolbar(ToolbarGroup(Button("", "square.and.arrow.up"), Button("", "ellipsis")))));
    const GlassButtonScene scene = GlassButtonSceneOf(list, {0.0, 0.0}, 1.0);
    REQUIRE(scene.groups.size() == 1);
    CHECK(scene.groups[0].container);
    CHECK(scene.groups[0].shapes.size() == 3);
    REQUIRE(scene.hits.size() == 3);
    CHECK(scene.hits[2].frame.width == scene.hits[0].frame.width + scene.hits[1].frame.width);
}

TEST_CASE("SearchField: in a toolbar group the width is ToolbarControlGroupSearchFieldStyle's 127 to 320 and the field draws no glass") {
    // Implementation.body: the field in _FlexFrameLayout(minWidth: 127 (0x405FC00000000000), maxWidth: 320 (0x4074000000000000)).
    const DrawList narrow = Drawn(Toolbar(ToolbarGroup(SearchField("Search"))), {100, 100});
    const DrawList wide = Drawn(Toolbar(ToolbarGroup(SearchField("Search"))), {900, 100});
    double narrowWidth = 0.0, wideWidth = 0.0;
    for (const DrawItem& item : narrow)
        if (item.kind == SearchFieldKind) narrowWidth = item.frame.width;
    for (const DrawItem& item : wide)
        if (item.kind == SearchFieldKind) {
            wideWidth = item.frame.width;
            const auto& drawing = *static_cast<const SearchFieldDrawing*>(item.payload.get());
            CHECK(drawing.inBar);
            for (const SearchFieldPart& part : SearchFieldParts(drawing, {item.frame.width, item.frame.height}))
                CHECK(part.kind != SearchFieldPart::Kind::Glass);
        }
    CHECK(narrowWidth == 127.0);
    CHECK(wideWidth == 320.0);
}
