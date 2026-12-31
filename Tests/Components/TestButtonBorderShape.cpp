// The glass button's border shape (26B131): SwiftUI's buttonBorderShape environment value, the shape DesignLibrary resolves from
// it, and the corner radius of the rounded rectangle. The radius and the encodings are checked against Apple's own functions run
// by `re judge`: Glassier-Evidence\Tools\Glass\GlassButtonCases.py writes BorderShapePath.txt and ButtonBorderShape.txt into
// GlassierReferences\DesignLibrary\GlassButton (gitignored); without them those cases print NOT VERIFIED and fail.

#include <Glassier/Components/Button.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SegmentedControl.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

std::vector<DrawItem> Buttons(const DrawList& list) {
    std::vector<DrawItem> out;
    for (const DrawItem& item : list)
        if (item.kind == GlassButtonKind) out.push_back(item);
    return out;
}

const GlassButtonDrawing& DrawingOf(const DrawItem& item) {
    return *static_cast<const GlassButtonDrawing*>(item.payload.get());
}

// One regular glass button under an optional buttonBorderShape; its draw item.
DrawItem OneButton(std::optional<ButtonBorderShape> shape, ControlSize controlSize = ControlSize::Regular) {
    Element element = std::move(HStack({}, Button("Save")))
                          .Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>())
                          .Environment<ControlSizeKey>(controlSize)
                          .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle());
    if (shape) element = std::move(element).Environment<ButtonBorderShapeKey>(*shape);
    Graph graph(std::move(element));
    graph.Update();
    graph.Layout({600, 200});
    const std::vector<DrawItem> buttons = Buttons(graph.Draw());
    REQUIRE(buttons.size() == 1);
    return buttons[0];
}

} // namespace

TEST_CASE("ButtonBorderShape: the rounded rectangle's corner radius per control size, continuous") {
    CHECK(RoundedRectangleRadius(ControlSize::Mini) == 4.0);
    CHECK(RoundedRectangleRadius(ControlSize::Small) == 5.0);
    CHECK(RoundedRectangleRadius(ControlSize::Regular) == 6.0);
    CHECK(RoundedRectangleRadius(ControlSize::Large) == 7.0);
    CHECK(RoundedRectangleRadius(ControlSize::ExtraLarge) == 9.0);
    CHECK(BorderShapeCornerStyle(BorderShape::RoundedRectangle) == CornerStyle::Continuous);
    CHECK(BorderShapeCornerStyle(BorderShape::Capsule) == CornerStyle::Continuous);
    const Rect wide{0.0, 0.0, 100.0, 22.0};
    CHECK(BorderShapeFrame(BorderShape::RoundedRectangle, wide).width == 100.0);
    CHECK(BorderShapeCornerRadius(BorderShape::RoundedRectangle, ControlSize::Small, wide) == 5.0);
    CHECK(BorderShapeCornerRadius(BorderShape::Capsule, ControlSize::Small, wide) == 11.0);
    // The circle is the square of the shorter side, centred.
    const Rect circle = BorderShapeFrame(BorderShape::Circle, wide);
    CHECK(circle.x == 39.0);
    CHECK(circle.width == 22.0);
    CHECK(BorderShapeCornerRadius(BorderShape::Circle, ControlSize::Small, wide) == 11.0);
}

TEST_CASE("ButtonBorderShape: the path ResolvedControlBorderShape.path(in:) builds, against Apple's function") {
    const auto file = AppleResource("DesignLibrary/GlassButton/BorderShapePath.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/GlassButton/BorderShapePath.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        int byte = 0, storage = 0;
        Rect rect;
        fields >> byte >> rect.x >> rect.y >> rect.width >> rect.height >> storage;
        INFO(line);
        // The byte: a ControlSize (0..4) is the rounded rectangle's payload, 5 the capsule, 6 the circle.
        const BorderShape shape = byte == 5 ? BorderShape::Capsule : byte == 6 ? BorderShape::Circle : BorderShape::RoundedRectangle;
        const ControlSize controlSize = byte <= 4 ? static_cast<ControlSize>(byte) : ControlSize::Regular;
        if (shape == BorderShape::Circle) {
            CHECK(storage == 1);
            std::string x, y, w, h;
            fields >> x >> y >> w >> h;
            const Rect frame = BorderShapeFrame(shape, rect);
            CHECK(FromBits(x) == frame.x);
            CHECK(FromBits(y) == frame.y);
            CHECK(FromBits(w) == frame.width);
            CHECK(FromBits(h) == frame.height);
        } else {
            CHECK(storage == 2);
            std::string radius;
            fields >> radius;
            CHECK(FromBits(radius) == BorderShapeCornerRadius(shape, controlSize, rect));
        }
        ++cases;
    }
    CHECK(cases == 21);
    std::cout << "[ButtonBorderShape] " << cases << " judged path cases from " << file.string() << "\n";
}

TEST_CASE("ButtonBorderShape: SwiftUI's and DesignLibrary's values and defaults, against Apple's getters") {
    CHECK(ButtonBorderShapeKey::DefaultValue() == ButtonBorderShape::Automatic());
    CHECK(ButtonBorderShape::RoundedRectangle(12.5).kind == ButtonBorderShape::Kind::RoundedRectangleRadius);
    CHECK(ButtonBorderShape::RoundedRectangle(12.5).radius == 12.5);

    const auto file = AppleResource("DesignLibrary/GlassButton/ButtonBorderShape.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/GlassButton/ButtonBorderShape.txt is absent\n";
        return;
    }
    std::map<std::string, std::string> values;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string image, name, bytes;
        fields >> image >> name >> bytes;
        values[image + " " + name] = bytes;
    }
    REQUIRE(values.size() == 11);
    // SwiftUI: the empty cases carry tag 1 and their number in the payload word; roundedRectangle(radius:) is the payload, tag 0.
    const auto swiftui = [](const ButtonBorderShape& shape) {
        std::ostringstream hex;
        const bool payload = shape.kind == ButtonBorderShape::Kind::RoundedRectangleRadius;
        const std::uint64_t word = payload ? std::bit_cast<std::uint64_t>(shape.radius) : static_cast<std::uint64_t>(shape.kind);
        for (int i = 0; i < 8; ++i)
            hex << std::hex << ((word >> (8 * i)) & 0xF0) / 16 << ((word >> (8 * i)) & 0xF);
        hex << (payload ? "00" : "01");
        return hex.str();
    };
    CHECK(values["SwiftUI automatic"] == swiftui(ButtonBorderShape::Automatic()));
    CHECK(values["SwiftUI capsule"] == swiftui(ButtonBorderShape::Capsule()));
    CHECK(values["SwiftUI roundedRectangle"] == swiftui(ButtonBorderShape::RoundedRectangle()));
    CHECK(values["SwiftUI roundedRectangleRadius12.5"] == swiftui(ButtonBorderShape::RoundedRectangle(12.5)));
    CHECK(values["SwiftUI circle"] == swiftui(ButtonBorderShape::Circle()));
    CHECK(values["SwiftUI ButtonBorderShapeKey.defaultValue"] == swiftui(ButtonBorderShapeKey::DefaultValue()));
    // DesignLibrary: one byte, its Kind.
    const auto designLibrary = [](DesignLibraryBorderShape shape) {
        std::ostringstream hex;
        hex << std::hex << static_cast<int>(shape) / 16 << static_cast<int>(shape) % 16 << "0000000000000000";
        return hex.str();
    };
    CHECK(values["DesignLibrary automatic"] == designLibrary(DesignLibraryBorderShape::Automatic));
    CHECK(values["DesignLibrary capsule"] == designLibrary(DesignLibraryBorderShape::Capsule));
    CHECK(values["DesignLibrary roundedRectangle"] == designLibrary(DesignLibraryBorderShape::RoundedRectangle));
    CHECK(values["DesignLibrary circular"] == designLibrary(DesignLibraryBorderShape::Circular));
    CHECK(values["DesignLibrary __Key_buttonBorderShape.defaultValue"] == designLibrary(DesignLibraryBorderShape::Automatic));
}

TEST_CASE("ButtonBorderShape: SwiftUI's shape as DesignLibraryBorderedButtonStyle hands it to DesignLibrary") {
    CHECK(DesignLibraryBorderShapeOf(ButtonBorderShape::Automatic()) == DesignLibraryBorderShape::Automatic);
    CHECK(DesignLibraryBorderShapeOf(ButtonBorderShape::Capsule()) == DesignLibraryBorderShape::Capsule);
    CHECK(DesignLibraryBorderShapeOf(ButtonBorderShape::RoundedRectangle()) == DesignLibraryBorderShape::RoundedRectangle);
    CHECK(DesignLibraryBorderShapeOf(ButtonBorderShape::Circle()) == DesignLibraryBorderShape::Circular);
    // The radius is dropped: the rounded rectangle takes the control size's.
    CHECK(DesignLibraryBorderShapeOf(ButtonBorderShape::RoundedRectangle(12.5)) == DesignLibraryBorderShape::RoundedRectangle);

    CHECK(GlassButtonBorderShape(ControlSize::Regular, false, DesignLibraryBorderShape::Capsule) == BorderShape::Capsule);
    CHECK(GlassButtonBorderShape(ControlSize::Mini, false, DesignLibraryBorderShape::Capsule) == BorderShape::Capsule);
    CHECK(GlassButtonBorderShape(ControlSize::Large, false, DesignLibraryBorderShape::RoundedRectangle) ==
          BorderShape::RoundedRectangle);
    CHECK(GlassButtonBorderShape(ControlSize::Large, true, DesignLibraryBorderShape::Circular) == BorderShape::Circle);
    CHECK(GlassButtonBorderShape(ControlSize::Small, false, DesignLibraryBorderShape::Automatic) == BorderShape::RoundedRectangle);
}

TEST_CASE("ButtonBorderShape: the environment value switches every glass button to a capsule") {
    const DrawItem automatic = OneButton(std::nullopt);
    CHECK(DrawingOf(automatic).shape == BorderShape::RoundedRectangle);
    std::vector<GlassButtonPart> parts = GlassButtonParts(DrawingOf(automatic), {automatic.frame.width, automatic.frame.height});
    REQUIRE(!parts.empty());
    CHECK(parts.front().kind == GlassButtonPart::Kind::Glass);
    CHECK(parts.front().shape == BorderShape::RoundedRectangle);
    CHECK(parts.front().cornerStyle == CornerStyle::Continuous);
    CHECK(parts.front().cornerRadius == 6.0);

    const DrawItem capsule = OneButton(ButtonBorderShape::Capsule(), ControlSize::Mini);
    CHECK(DrawingOf(capsule).shape == BorderShape::Capsule);
    parts = GlassButtonParts(DrawingOf(capsule), {capsule.frame.width, capsule.frame.height});
    CHECK(parts.front().shape == BorderShape::Capsule);
    CHECK(parts.front().cornerRadius == capsule.frame.height / 2.0);

    const DrawItem radius = OneButton(ButtonBorderShape::RoundedRectangle(12.5), ControlSize::Small);
    CHECK(DrawingOf(radius).shape == BorderShape::RoundedRectangle);
    CHECK(GlassButtonParts(DrawingOf(radius), {radius.frame.width, radius.frame.height}).front().cornerRadius == 5.0);

    // The circle takes the circle's lengths for the flexible padding.
    const DrawItem circle = OneButton(ButtonBorderShape::Circle());
    CHECK(DrawingOf(circle).shape == BorderShape::Circle);
    CHECK(circle.frame.width == 28.0 + 2.0 * GlassButtonCircleLengths[2]);
}

TEST_CASE("ButtonBorderShape: the bordered controls that are no glass follow the environment too") {
    // The corner radius of the first fill each control draws, and its height.
    const auto border = [](Element control, std::optional<ButtonBorderShape> shape) {
        Element element = HStack({}, std::move(control)).Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>());
        if (shape) element = std::move(element).Environment<ButtonBorderShapeKey>(*shape);
        Graph graph(std::move(element));
        graph.Update();
        graph.Layout({600, 200});
        const DrawList list = graph.Draw();
        std::vector<ControlOverlay> parts;
        std::vector<ControlGlass> glasses;
        AppendPushButtons(list, {}, parts), AppendPopUpButtons(list, {}, parts), AppendSegmentedControls(list, {}, 1.0, std::nullopt, parts, glasses, nullptr);
        REQUIRE(!parts.empty());
        return std::pair{parts.front().cornerRadius, parts.front().frame.height};
    };
    const std::function<Element()> controls[] = {[] { return PushButton("Save", {}); }, [] { return PopUpButton({"One", "Two"}, 0, {}); }, [] { return SegmentedControl({"One", "Two"}, 0, {}); }};
    for (const auto& control : controls) {
        CHECK(border(control(), std::nullopt).first == 6.0);
        const auto [capsule, height] = border(control(), ButtonBorderShape::Capsule());
        CHECK(capsule == height / 2.0);
        CHECK(border(control(), ButtonBorderShape::Circle()).first == height / 2.0);
    }
}

TEST_CASE("ButtonBorderShape: the hit area follows the corner radius and the circle") {
    const Size size{60.0, 24.0};
    CHECK(GlassButtonContains(BorderShape::RoundedRectangle, size, {30.0, 12.0}, ControlSize::Regular));
    CHECK(GlassButtonContains(BorderShape::RoundedRectangle, size, {6.0, 1.0}, ControlSize::Regular));
    CHECK_FALSE(GlassButtonContains(BorderShape::RoundedRectangle, size, {0.5, 0.5}, ControlSize::Regular));
    CHECK(GlassButtonContains(BorderShape::Circle, size, {30.0, 12.0}, ControlSize::Regular));
    CHECK_FALSE(GlassButtonContains(BorderShape::Circle, size, {5.0, 12.0}, ControlSize::Regular));
}

// The FixedRoundedRect in the path's box (the record CALayer.setRoundedCorners(from:) reads for the glass's SDF element): the
// rounded rectangle and the capsule are both kind 0 with the continuous style, their radius the box's corner width.
TEST_CASE("BorderShapeRoundedRect: the path's FixedRoundedRect is kind 0, continuous, as judged") {
    const auto file = AppleResource("DesignLibrary/GlassButton/BorderShapeRoundedRect.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/GlassButton/BorderShapeRoundedRect.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        int byte = 0, kind = 0, style = 0;
        Rect rect;
        std::string width, height;
        fields >> byte >> rect.x >> rect.y >> rect.width >> rect.height >> width >> height >> kind >> style;
        INFO(line);
        const BorderShape shape = byte == 5 ? BorderShape::Capsule : BorderShape::RoundedRectangle;
        const ControlSize controlSize = byte <= 4 ? static_cast<ControlSize>(byte) : ControlSize::Regular;
        const Glassier::Material::SdfEffect::FixedRoundedRect r = BorderShapeRoundedRect(shape, controlSize, rect);
        CHECK(r.x == rect.x);
        CHECK(r.y == rect.y);
        CHECK(r.width == rect.width);
        CHECK(r.height == rect.height);
        CHECK(r.cornerWidth == FromBits(width));
        CHECK(r.cornerHeight == FromBits(height));
        CHECK(int(r.kind) == kind);
        CHECK(int(r.style) == style);
        ++cases;
    }
    CHECK(cases == 18);
    CHECK_THROWS_AS(BorderShapeRoundedRect(BorderShape::Circle, ControlSize::Regular, Rect{0, 0, 22, 22}), std::logic_error);
}
