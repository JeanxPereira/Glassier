// The glass Button on the Runtime, headless: its size from the read metrics (DesignLibrary's MacGlassButton, 26B131), an HStack
// of three, its parts, its colours per style and its hover and press states.

#include <Glassier/Components/Button.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

std::shared_ptr<const LabelMeasure> Fixed() {
    static const auto measure = std::make_shared<FixedMeasure>();
    return measure;
}

const GlassButtonDrawing& DrawingOf(const DrawItem& item) {
    return *static_cast<const GlassButtonDrawing*>(item.payload.get());
}

std::vector<DrawItem> Buttons(const DrawList& list) {
    std::vector<DrawItem> out;
    for (const DrawItem& item : list)
        if (item.kind == GlassButtonKind) out.push_back(item);
    return out;
}

} // namespace

TEST_CASE("GlassButton: an HStack of three regular glass buttons is laid out with the read metrics") {
    Element root = std::move(HStack({}, Button("One"), Button("Two words"), Button("Third")))
                       .Environment<LabelMeasureKey>(Fixed())
                       .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle());
    Graph graph(std::move(root));
    graph.Update();
    graph.Layout({600, 200});
    const std::vector<DrawItem> buttons = Buttons(graph.Draw());
    REQUIRE(buttons.size() == 3);

    // .regular is the medium size class: the ideal horizontal length 12 on each side (the label fits), the vertical padding 4.
    const double ideal = GlassButtonIdealLength(MacSizeClass::Medium, BorderShape::Capsule);
    const double vertical = GlassButtonVerticalPadding(MacSizeClass::Medium);
    CHECK(ideal == 12.0);
    CHECK(vertical == 4.0);
    const double labels[3] = {21.0, 63.0, 35.0};
    double x = buttons[0].frame.x;
    for (int i = 0; i < 3; ++i) {
        INFO("button " << i);
        CHECK(DrawingOf(buttons[i]).sizeClass == MacSizeClass::Medium);
        CHECK(DrawingOf(buttons[i]).shape == BorderShape::RoundedRectangle); // .automatic at .regular, outside a bar
        CHECK(buttons[i].frame.width == labels[i] + 2.0 * ideal);
        CHECK(buttons[i].frame.height == 16.0 + 2.0 * vertical);
        CHECK(buttons[i].frame.x == x);
        x += buttons[i].frame.width + 8.0; // the stack's default spacing between two leaves
    }
}

TEST_CASE("GlassButton: the flexible padding between the minimum and the ideal length takes the whole proposal") {
    GlassButtonDrawing drawing;
    drawing.label = {50.0, 16.0};
    const ProposedSize unspecified{};
    CHECK(GlassButtonSize(drawing, unspecified).width == 74.0);
    CHECK(GlassButtonSize(drawing, ProposedSize{80.0, 24.0}).width == 74.0);
    // 60 + 2 * 5 <= 66 < 74: the insets are half the room left, the width the proposal's.
    CHECK(GlassButtonSize(drawing, ProposedSize{66.0, 24.0}).width == 66.0);
    // Below the minimum, the label is proposed what the minimum leaves.
    CHECK(GlassButtonSize(drawing, ProposedSize{40.0, 24.0}).width == 40.0);
    CHECK(GlassButtonSize(drawing, ProposedSize{40.0, 24.0}).height == 24.0);
}

TEST_CASE("GlassButton: the automatic border shape is a capsule at large sizes or in a bar, else a rounded rectangle") {
    CHECK(GlassButtonBorderShape(ControlSize::Regular) == BorderShape::RoundedRectangle);
    CHECK(GlassButtonBorderShape(ControlSize::Mini) == BorderShape::RoundedRectangle);
    CHECK(GlassButtonBorderShape(ControlSize::Regular, true) == BorderShape::Capsule);
    CHECK(GlassButtonBorderShape(ControlSize::Large) == BorderShape::Capsule);
    CHECK(GlassButtonBorderShape(ControlSize::ExtraLarge) == BorderShape::Capsule);
}

TEST_CASE("GlassButton: a large button is a capsule with the large metrics") {
    Element root = std::move(HStack({}, Button("Go")))
                       .Environment<LabelMeasureKey>(Fixed())
                       .Environment<ControlSizeKey>(ControlSize::Large)
                       .Environment<ButtonStyleKey>(ButtonStyle::GlassProminent());
    Graph graph(std::move(root));
    graph.Update();
    graph.Layout({600, 200});
    const std::vector<DrawItem> buttons = Buttons(graph.Draw());
    REQUIRE(buttons.size() == 1);
    CHECK(DrawingOf(buttons[0]).shape == BorderShape::Capsule);
    CHECK(DrawingOf(buttons[0]).tintProminence == TintProminence::Increased);
    CHECK(buttons[0].frame.width == 14.0 + 2.0 * 14.0);
    CHECK(buttons[0].frame.height == 16.0 + 2.0 * 6.0);
}

TEST_CASE("GlassButton: the parts of a placed button, glass then label, and the label colour per style") {
    GlassButtonDrawing drawing;
    drawing.title = "Save";
    drawing.label = {28.0, 16.0};
    const Size size{52.0, 24.0};
    std::vector<GlassButtonPart> parts = GlassButtonParts(drawing, size);
    REQUIRE(!parts.empty());
    CHECK(parts.front().kind == GlassButtonPart::Kind::Glass);
    CHECK(parts.front().cornerRadius == 12.0);
    REQUIRE(parts.front().glass.has_value());
    CHECK(parts.front().glass->Width == 52.0);
    CHECK(!parts.front().glass->Tint.has_value());
    const GlassButtonPart& label = parts.back();
    CHECK(label.kind == GlassButtonPart::Kind::Label);
    CHECK(label.frame.x == 12.0);
    CHECK(label.frame.y == 4.0);
    REQUIRE(label.color.has_value()); // .primary: labelColor
    CHECK(label.color->a == doctest::Approx(0xd8 / 255.0));

    drawing.style = ButtonStyle::GlassProminent();
    drawing.tintProminence = TintProminence::Increased;
    parts = GlassButtonParts(drawing, size);
    REQUIRE(parts.front().glass->Tint.has_value()); // the accent colour
    REQUIRE(parts.back().color.has_value());        // the automatic contrast colour over the accent: white
    CHECK(parts.back().color->r == 1.0f);
    CHECK(parts.back().color->a == 1.0f);
}

TEST_CASE("GlassButton: hover and press") {
    ButtonTracker tracker;
    const Size size{52.0, 24.0};
    CHECK(tracker.State() == InteractionState::Idle);
    CHECK_FALSE(tracker.Handle(ButtonTracker::Event::Move, {26, 12}, BorderShape::Capsule, size));
    CHECK(tracker.State() == InteractionState::Rollover);
    CHECK_FALSE(tracker.Handle(ButtonTracker::Event::Move, {1, 1}, BorderShape::Capsule, size)); // outside the capsule's corner
    CHECK(tracker.State() == InteractionState::Idle);
    tracker.Handle(ButtonTracker::Event::Down, {26, 12}, BorderShape::Capsule, size);
    CHECK(tracker.State() == InteractionState::Pressed);
    CHECK(tracker.Handle(ButtonTracker::Event::Up, {26, 12}, BorderShape::Capsule, size));
    CHECK(tracker.State() == InteractionState::Rollover);
    tracker.SetEnabled(false);
    CHECK(tracker.State() == InteractionState::Disabled);

    GlassButtonDrawing drawing;
    drawing.label = {28.0, 16.0};
    drawing.interaction = InteractionState::Rollover;
    bool fill = false;
    for (const GlassButtonPart& part : GlassButtonParts(drawing, size))
        if (part.kind == GlassButtonPart::Kind::Fill && part.color && part.color->a > 0.0f) fill = true; // quinary
    CHECK(fill);
    CHECK_FALSE(GlassButtonParts(drawing, size).front().glass->Variant != Material::Recipe::GlassVariant::Regular);
}

TEST_CASE("GlassButton: the system font measures a regular label when the font is present") {
    const std::filesystem::path font = AssetFile(Glassier::Asset::SystemFont({}));
    if (font.empty()) {
        Unverified() << "NOT VERIFIED: Assets/System/Library/Fonts/SFNS.ttf is absent\n";
        return;
    }
    std::string error;
    std::shared_ptr<const LabelMeasure> measure = MakeSystemLabelMeasure(font, &error);
    REQUIRE(measure);
    std::vector<std::string> seams;
    const Size size = measure->Measure("Hello", 13.0, 1.0, seams);
    CHECK(seams.empty());
    CHECK(size.height == 16.0);
    CHECK(size.width > 0.0);
}
