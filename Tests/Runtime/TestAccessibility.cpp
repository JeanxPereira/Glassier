#include <doctest/doctest.h>

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Checkbox.h>
#include <Glassier/Components/DisclosureGroup.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/List.h>
#include <Glassier/Components/PlainButton.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/SidebarList.h>
#include <Glassier/Components/SliderControl.h>
#include <Glassier/Components/Stepper.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

using Role = AccessibilityRole;
using Nodes = std::vector<AccessibilityNode>;

struct Stage {
    HostingView view;
    HostingEnvironment environment;
    Size body;
    explicit Stage(Element root, Size size = {400.0, 300.0}) : view(std::move(root)), body(size) {
        environment.measure = std::make_shared<FixedMeasure>();
        view.Layout(body, environment);
    }
    Nodes Tree() {
        view.Layout(body, environment);
        return view.Accessibility();
    }
};

const AccessibilityNode* Named(const Nodes& nodes, const std::string& label) {
    for (const AccessibilityNode& node : nodes) {
        if (node.label == label && node.role != Role::StaticText) return &node;
        if (const AccessibilityNode* const inside = Named(node.children, label)) return inside;
    }
    return nullptr;
}
const AccessibilityNode* OfRole(const Nodes& nodes, Role role) {
    for (const AccessibilityNode& node : nodes) {
        if (node.role == role) return &node;
        if (const AccessibilityNode* const inside = OfRole(node.children, role)) return inside;
    }
    return nullptr;
}

} // namespace

TEST_CASE("accessibility: a text, a symbol and a shape") {
    const Nodes tree = Stage(VStack({}, Components::Text("Hello"), LevelSymbol("star.fill", 13.0, Symbol::MediumRegularScalars, HierarchicalLevel::Primary), Shape(ShapeKind::Rectangle, Color{}))).Tree();
    REQUIRE(tree.size() == 2);
    CHECK(tree[0].role == Role::StaticText);
    CHECK(tree[0].label == "Hello");
    CHECK(tree[1].role == Role::Image);
    CHECK(tree[1].label == "star fill");
}

TEST_CASE("accessibility: ignore, contain and combine") {
    const auto pair = [] { return VStack({}, Components::Text("One").AccessibilityIdentifier("a"), Components::Text("Two").AccessibilityIdentifier("b")); };
    const Nodes ignored = Stage(pair().AccessibilityElement().AccessibilityLabel("Both")).Tree();
    REQUIRE(ignored.size() == 1);
    CHECK(ignored[0].children.empty());
    CHECK(ignored[0].label == "Both");
    const Nodes contained = Stage(pair().AccessibilityElement(AccessibilityChildren::Contain)).Tree();
    REQUIRE(contained.size() == 1);
    CHECK(contained[0].role == Role::Group);
    CHECK(contained[0].children.size() == 2);
    const Nodes combined = Stage(pair().AccessibilityElement(AccessibilityChildren::Combine)).Tree();
    REQUIRE(combined.size() == 1);
    CHECK(combined[0].label == "One, Two");
    CHECK(combined[0].identifier == "a-b");
}

TEST_CASE("accessibility: a hidden view is passed over, a priority goes first") {
    const Nodes tree = Stage(VStack({}, Components::Text("One"), Components::Text("Two").AccessibilityHidden(), Components::Text("Three").AccessibilitySortPriority(1.0))).Tree();
    REQUIRE(tree.size() == 2);
    CHECK(tree[0].label == "Three");
    CHECK(tree[1].label == "One");
}

TEST_CASE("accessibility: traits, a tap gesture and the actions of a view") {
    int taps = 0, up = 0;
    Stage stage(VStack({}, Components::Text("Title").AccessibilityAddTraits(AccessibilityTraits::IsHeader),
                       Components::Text("Tap").OnTapGesture([&] { ++taps; }).AccessibilityAddTraits(AccessibilityTraits::IsButton | AccessibilityTraits::IsSelected),
                       Shape(ShapeKind::Circle, Color{}).AccessibilityLabel("Dial").AccessibilityValue("3").AccessibilityAdjustableAction([&](AccessibilityAdjustment to) {
                           up += to == AccessibilityAdjustment::Increment ? 1 : -1;
                       })));
    const Nodes tree = stage.Tree();
    REQUIRE(tree.size() == 3);
    CHECK(tree[0].role == Role::Heading);
    CHECK(tree[1].role == Role::Button);
    CHECK(tree[1].selected == true);
    tree[1].press();
    CHECK(taps == 1);
    CHECK(tree[2].label == "Dial");
    CHECK(tree[2].value == "3");
    tree[2].adjust(AccessibilityAdjustment::Increment);
    CHECK(up == 1);
}

TEST_CASE("accessibility: a button does what it does, a disabled one nothing") {
    int presses = 0;
    Stage stage(VStack({}, PushButton("Save", [&] { ++presses; }), PlainButton(HStack({}, LevelSymbol("gear", 13.0, Symbol::MediumRegularScalars, HierarchicalLevel::Primary), Components::Text("Options")), [&] { presses += 10; }),
                       PushButton("Off", [&] { presses += 100; }).Disabled()));
    const Nodes tree = stage.Tree();
    REQUIRE(tree.size() == 3);
    CHECK(tree[0].role == Role::Button);
    CHECK(tree[0].label == "Save");
    tree[0].press();
    // The symbol beside the text is not part of the name.
    CHECK(tree[1].label == "Options");
    CHECK(tree[1].children.empty());
    CHECK(tree[1].focusable);
    tree[1].press();
    CHECK(presses == 11);
    CHECK_FALSE(tree[2].enabled);
    CHECK_FALSE(tree[2].press);
}

TEST_CASE("accessibility: the values of controls") {
    double slid = 0.0, stepped = 0.0;
    int picked = -1;
    StepperModel model;
    model.value = 4.0, model.maxValue = 9.0;
    Stage stage(VStack({}, SliderControl(0.5, [&](double v) { slid = v; }), Stepper(model, [&](double v) { stepped = v; }), SegmentedControl({"Day", "Week"}, 0, [&](int i) { picked = i; })));
    const Nodes tree = stage.Tree();
    const AccessibilityNode* const slider = OfRole(tree, Role::Slider);
    REQUIRE(slider);
    CHECK(slider->range->value == 0.5);
    slider->setValue(0.25);
    CHECK(slid == 0.25);
    const AccessibilityNode* const stepper = OfRole(tree, Role::Stepper);
    REQUIRE(stepper);
    CHECK(stepper->range->maximum == 9.0);
    stepper->adjust(AccessibilityAdjustment::Decrement);
    CHECK(stepped == 3.0);
    const AccessibilityNode* const group = OfRole(tree, Role::RadioGroup);
    REQUIRE(group);
    REQUIRE(group->children.size() == 2);
    CHECK(group->children[0].selected == true);
    CHECK(group->children[1].label == "Week");
    CHECK(group->children[1].id.part == 2);
    group->children[1].press();
    CHECK(picked == 1);
}

TEST_CASE("accessibility: a form's row names its control") {
    bool on = false;
    std::vector<FormRowSpec> rows;
    rows.push_back(FormRow("Wi-Fi", Switch(false, [&](bool to) { on = to; })));
    std::vector<FormSectionSpec> sections;
    sections.push_back(FormSection("Network", std::move(rows)));
    Stage stage(GroupedFormView(std::move(sections)));
    const Nodes tree = stage.Tree();
    const AccessibilityNode* const heading = OfRole(tree, Role::Heading);
    REQUIRE(heading);
    CHECK(heading->label == "Network");
    const AccessibilityNode* const control = OfRole(tree, Role::Switch);
    REQUIRE(control);
    CHECK(control->label == "Wi-Fi");
    CHECK(control->checked == 0);
    control->press();
    CHECK(on);
}

TEST_CASE("accessibility: a field is read and written") {
    std::string text = "Ann";
    Stage stage(TextField("Name", "Ann", [&](std::string to) { text = std::move(to); }));
    Nodes tree = stage.Tree();
    REQUIRE(tree.size() == 1);
    CHECK(tree[0].role == Role::TextField);
    CHECK(tree[0].label == "Name");
    CHECK(tree[0].value == "Ann");
    CHECK(tree[0].editable);
    tree[0].setText("Bob");
    CHECK(text == "Bob");
    tree[0].setText("");
    CHECK(text.empty());
    tree[0].focus();
    CHECK(stage.Tree()[0].focused);
}

TEST_CASE("accessibility: a sidebar's rows, the selected one with the keys") {
    struct Root {
        State<std::string> chosen = std::string("b");
        Element body() { return SidebarList({{"Places", {{"a", "Home", "house"}, {"b", "Files", "folder"}}}}, Binding<std::string>(chosen)); }
    };
    Stage stage(Root{});
    REQUIRE(stage.view.Input().FocusList());
    Nodes tree = stage.Tree();
    const AccessibilityNode* const list = OfRole(tree, Role::Outline);
    REQUIRE(list);
    const AccessibilityNode *home = Named(tree, "Home"), *files = Named(tree, "Files");
    REQUIRE(home);
    REQUIRE(files);
    CHECK(home->role == Role::Row);
    CHECK(home->position == 1);
    CHECK(files->count == 2);
    CHECK(files->selected == true);
    CHECK(files->focused);
    home->select();
    tree = stage.Tree();
    CHECK(Named(tree, "Home")->selected == true);
    CHECK(Named(tree, "Home")->focused);
    CHECK_FALSE(Named(tree, "Files")->focused);
}

TEST_CASE("accessibility: a list's rows are called by their texts and come into view") {
    struct Root {
        State<std::optional<std::string>> chosen = std::optional<std::string>();
        Element body() {
            LazySection section;
            section.count = 100;
            section.row = [](std::size_t i) { return HStack({}, Components::Text("Row " + std::to_string(i)), Components::Text("detail")); };
            return List({section}, Binding<std::optional<std::string>>(chosen));
        }
    };
    Stage stage(Root{}, {300.0, 200.0});
    Nodes tree = stage.Tree();
    const AccessibilityNode* const row = Named(tree, "Row 1, detail");
    REQUIRE(row);
    CHECK(row->role == Role::Row);
    CHECK(row->position == 2);
    CHECK(row->count == 100);
    CHECK(row->children.empty());
    REQUIRE(row->focus);
    row->focus();
    tree = stage.Tree();
    CHECK(Named(tree, "Row 1, detail")->focused);
    // One that is laid out below what shows.
    const AccessibilityNode* const list = OfRole(tree, Role::Outline);
    REQUIRE(list);
    const auto below = std::ranges::find_if(list->children, &AccessibilityNode::offscreen);
    if (below != list->children.end()) {
        const std::string name = below->label;
        REQUIRE(below->reveal);
        below->reveal();
        tree = stage.Tree();
        CHECK_FALSE(Named(tree, name)->offscreen);
    }
}

TEST_CASE("accessibility: a table's headers and rows") {
    std::vector<TableColumn> columns(2);
    columns[0].title = "Name", columns[0].width = 100.0;
    columns[1].title = "Kind", columns[1].width = 100.0;
    std::vector<TableRow> rows(2);
    rows[0].cells = {"Notes", "Text"}, rows[0].id = "n";
    rows[1].cells = {"Photo", "Image"}, rows[1].id = "p";
    struct Root {
        std::vector<TableColumn> columns;
        std::vector<TableRow> rows;
        State<std::set<std::string>> chosen = std::set<std::string>();
        Element body() {
            TableOptions options;
            options.selection = Binding<std::set<std::string>>(chosen);
            return Table(columns, rows, options);
        }
    };
    Stage stage(Root{columns, rows});
    Nodes tree = stage.Tree();
    REQUIRE(OfRole(tree, Role::Table));
    const AccessibilityNode* const header = OfRole(tree, Role::ColumnHeader);
    REQUIRE(header);
    CHECK(header->label == "Name");
    const AccessibilityNode* const photo = Named(tree, "Photo, Image");
    REQUIRE(photo);
    CHECK(photo->selected == false);
    photo->select();
    tree = stage.Tree();
    CHECK(Named(tree, "Photo, Image")->selected == true);
}

TEST_CASE("accessibility: a disclosure group's triangle is called by its label") {
    Stage stage(DisclosureGroup("Advanced", {Components::Text("Inside")}));
    Nodes tree = stage.Tree();
    const AccessibilityNode* const triangle = OfRole(tree, Role::DisclosureTriangle);
    REQUIRE(triangle);
    CHECK(triangle->label == "Advanced");
    CHECK(triangle->expanded == false);
    triangle->expand(true);
    CHECK(OfRole(stage.Tree(), Role::DisclosureTriangle)->expanded == true);
}
