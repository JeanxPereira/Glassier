#include "Pages.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ColorSlider.h>
#include <Glassier/Components/Toolbar.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Checkbox.h>
#include <Glassier/Components/ComboBox.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/SliderControl.h>
#include <Glassier/Components/Stepper.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Components/TabView.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/DatePicker.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/UI.h>
#include <GlassierApp/App.h>
#include <GlassierApp/SettingsSurface.h>
#include <GlassierApp/SettingsWindow.h>
#include <GlassierApp/Stage.h>
#include <GlassierApp/Window.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace ComponentsApp;
using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::UI;
using Components::Text;

// A label before a control.
Element Row(std::string title, Element control) { return HStack(Center, 10, Text(title), std::move(control).Accessibility({.name = title})); }

// A page: its rows from the top-left of the detail, under the title bar.
Element Page(Element rows) { return VStack(Leading, 0, std::move(rows), Spacer()).Padding(24.0); }

// An action captures the page by copy (`[*this]`): its States share their boxes with the page's node, so the write reaches the node
// whatever page value the description came from.
struct ButtonsPage {
    State<int> count = 0, choice = 1;
    State<bool> checked = true;
    Element body() {
        auto push = HStack(Center, 10, PushButton("Cancel", [*this] { count = 0; }), PushButton("Done", [*this] { count += 1; }, true),
                           PushButton("Off").Disabled());
        auto glass = Row(std::format("Pressed {} times", *count), ActionButton("Press", [*this] { count += 1; }).ButtonStyle(GlassStyle));
        auto plain = HStack(Center, 16, ActionButton("Clear", [*this] { count = 0; }), ActionButton("Add", "plus"_symbol, [*this] { count += 1; }),
                            PlainButton(VStack(Leading, 2, Text("A label of any view"), Text("Pressed as one", 11, Components::HierarchicalLevel::Secondary)),
                                        [*this] { count += 1; }),
                            ActionButton("Off", [] {}).Disabled())
                         .ButtonStyle(Plain);
        auto boxes = HStack(Center, 16, Checkbox("Show on Dock", checked), Element(CheckboxView{"Some", CheckValue::Mixed, {}}),
                            Checkbox("Unavailable", true).Disabled());
        auto radios = HStack(Center, 16, RadioButton("Small", choice, 0), RadioButton("Medium", choice, 1), RadioButton("Large", choice, 2));
        return Page(VStack(Leading, 20, std::move(push), std::move(glass), std::move(plain), std::move(boxes), std::move(radios)));
    }
};

struct SwitchesPage {
    State<bool> first = true, second = false;
    State<double> amount = 0.4;
    Element body() {
        auto sizes = HStack(Center, 12, Switch(first).ControlSize(Mini), Switch(first).ControlSize(Small), Switch(first),
                            Switch(first).ControlSize(Large), Switch(first).ControlSize(ExtraLarge));
        return Page(VStack(Leading, 20, Row("Wi-Fi", std::move(sizes)), Row("Bluetooth", Switch(second)), Row("Unavailable", Switch(true).Disabled()),
                           Row("Amount", HStack({}, Slider(amount)))));
    }
};

MenuItem Titled(std::string title, std::vector<MenuItem> submenu = {}, std::string key = {}) {
    MenuItem item;
    item.title = std::move(title), item.submenu = std::move(submenu), item.keyEquivalent = std::move(key);
    return item;
}

// A table of four columns, and an outline whose folders open and close.
struct TablesPage {
    State<bool> documentsOpen = true, projectsOpen = false;
    Element body() {
        const auto row = [](std::vector<std::string> cells, int level = 0, std::optional<bool> open = std::nullopt) {
            TableRow made;
            made.id = cells.front();
            made.cells = std::move(cells), made.level = level, made.expandable = open.has_value(), made.expanded = open.value_or(false);
            return made;
        };
        std::vector<TableRow> files = {row({"Invoice.pdf", "Today, 09:12", "182 KB", "PDF document"}),
                                       row({"Notes.txt", "Yesterday, 18:40", "4 KB", "Plain text"}),
                                       row({"Photo.heic", "12 December 2026", "2.4 MB", "HEIF image"}),
                                       row({"Budget.numbers", "3 December 2026", "96 KB", "Numbers spreadsheet"})};
        std::vector<TableRow> tree = {row({"Documents", "--"}, 0, *documentsOpen)};
        if (*documentsOpen) {
            tree.push_back(row({"Projects", "--"}, 1, *projectsOpen));
            if (*projectsOpen) tree.push_back(row({"Glassier", "--"}, 2)), tree.push_back(row({"Notes", "--"}, 2));
            tree.push_back(row({"Letter.pages", "48 KB"}, 1));
        }
        tree.push_back(row({"Downloads", "--"}, 0, false));
        // Downloads never opens here.
        auto expand = [*this](const std::string& id, bool open) {
            if (id == "Documents") documentsOpen = open;
            else if (id == "Projects") projectsOpen = open;
        };
        // A table scrolls and would share the page's height with its spacer: each has that of its rows.
        const auto high = [](const std::vector<TableRow>& rows) { return 43.0 + 24.0 * static_cast<double>(rows.size()); };
        const double filesHigh = high(files), treeHigh = high(tree);
        return Page(VStack(Leading, 20,
                           Table({{"Name", 100}, {"Date Modified", 115}, {"Size", 55}, {"Kind", 125}}, std::move(files)).Frame({.height = filesHigh}),
                           Table({{"Name", 220}, {"Size", 80}}, std::move(tree), {.expand = expand}).Frame({.height = treeHigh})));
    }
};

// Cards that a flick stops at one by one, smaller and fainter past the edges, a grid that makes only the cells it shows, and buttons that go to a place in it under a bar.
struct ScrollingPage {
    State<std::optional<std::string>> card = std::optional<std::string>("2");
    Element body() {
        const auto tile = [](std::size_t i, double side) {
            const float hue = static_cast<float>(i % 12) / 12.0f;
            return Shape(ShapeKind::RoundedRectangle, Color{0.25f + 0.6f * hue, 0.45f, 0.95f - 0.6f * hue, 1.0f}, 10.0)
                .Frame(std::nullopt, side)
                .Overlay(Components::BoldText(std::to_string(i + 1)));
        };
        auto strip = ScrollContainer{{.horizontal = true, .vertical = false},
                                     HStack(Center, 12, ForEach(20, [tile](std::size_t i) {
                                                return tile(i, 110.0).Frame({.width = 180.0}).ScrollTransition([](ScrollTransitionPhase phase) {
                                                    const double away = phase == ScrollTransitionPhase::Identity ? 0.0 : 1.0;
                                                    return VisualEffect{.opacity = 1.0 - 0.6 * away, .scaleX = 1.0 - 0.2 * away, .scaleY = 1.0 - 0.2 * away};
                                                });
                                            })).ScrollTargetLayout()};
        auto grid = ScrollViewReader([tile](const ScrollViewProxy& proxy) {
            const auto go = [proxy](std::string id) {
                return [proxy, id] { Runtime::WithAnimation(Runtime::Animation::Default(), [&] { proxy.ScrollTo(id, UnitPoint::Center()); }); };
            };
            auto cells = LazyVGrid({.columns = {GridItem{}, GridItem{}, GridItem{}, GridItem{}}, .spacing = 8.0}, {ForEach(1000, [tile](std::size_t i) { return tile(i, 48.0); })});
            auto bar = HStack(Center, 8, ActionButton("First", go("0")), ActionButton("500", go("499")), ActionButton("Last", go("999"))).ButtonStyle(GlassStyle);
            return Element(ScrollContainer{{}, std::move(cells)}).SafeAreaInset(Edge::Bottom, std::move(bar), 8.0);
        });
        return Page(VStack(Leading, 20, Element(std::move(strip)).ScrollTargetBehavior(ScrollTargetBehavior::ViewAligned()).ScrollPosition(card, UnitPoint::Leading()).ScrollIndicators(ScrollIndicatorVisibility::Hidden).Frame({.height = 110.0}),
                           Text("Card " + std::to_string(std::stoi(card->value_or("0")) + 1), {}, HierarchicalLevel::Secondary), std::move(grid).Frame({.height = 260.0})));
    }
};

// A list of sections whose rows are as high as what they hold, and two narrow ones that lose and gain rows.
struct ListsPage {
    struct Message {
        std::string from, subject, preview;
    };
    State<std::set<std::string>> chosen = std::set<std::string>{"1"};
    State<std::optional<std::string>> fruit = std::optional<std::string>();
    State<std::optional<std::string>> file = std::optional<std::string>("Projects");
    State<std::set<std::string>> open = std::set<std::string>{"Documents"};
    State<std::vector<std::string>> fruits = std::vector<std::string>{"Apple", "Banana", "Cherry", "Grape", "Lemon", "Mango", "Orange", "Peach"};
    Element body() {
        static const std::vector<Message> today = {{"Ana Souza", "Trip to Lisbon", "The hotel answered: the room is ours from Friday on."},
                                                   {"Marcos Lima", "Invoice for December", "It is in the folder, with the receipts of the month."},
                                                   {"Library", "Two books are due", ""}};
        static const std::vector<Message> before = {{"Clara Dias", "Photographs of the party", "All of them are in the shared album now."},
                                                    {"Rafael Nunes", "Lunch on Thursday", ""},
                                                    {"Studio", "The new sketches", "Three of them, the second is the one we liked."}};
        const auto message = [](const Message& m) {
            std::vector<Element> lines = {Components::BoldText(m.from), Text(m.subject)};
            if (!m.preview.empty()) lines.push_back(Text(m.preview, 11.0, HierarchicalLevel::Secondary));
            return Runtime::VStack({.alignment = Leading, .spacing = 2.0}, std::move(lines));
        };
        const auto from = [](const Message& m) { return m.from; };
        const auto header = [](const char* title) { return Components::SemiboldText(title, 11.0, HierarchicalLevel::Secondary); };
        auto mail = List({ForEach(today, from, message).Section(header("Today")), ForEach(before, from, message).Section(header("Yesterday"))}, {.selection = chosen});
        const auto name = [](const std::string& each) { return each; };
        const auto row = [](const std::string& each) { return Text(each); };
        const auto remove = [*this](const std::set<std::string>& ids) {
            Runtime::WithAnimation(Runtime::Animation::Default(), [&] { fruits.Update([&](std::vector<std::string>& all) { std::erase_if(all, [&](const std::string& each) { return ids.contains(each); }); }); });
        };
        auto plain = List({ForEach(*fruits, name, row)}, Binding(fruit), {.remove = remove, .style = ListStyle::Plain, .alternatingRows = true});
        const auto move = [*this](const std::vector<std::size_t>& from, std::size_t to) { fruits.Update([&](std::vector<std::string>& all) { Runtime::Move(all, from, to); }); };
        auto bordered = List({ForEach(*fruits, name, row).OnMove(move)}, Binding(fruit), {.remove = remove, .style = ListStyle::Bordered});
        struct Folder {
            std::string name;
            std::vector<Folder> inside = {};
            bool folder = false;
        };
        static const std::vector<Folder> folders = {{"Documents", {{"Projects", {{"Glassier"}, {"Notes"}}, true}, {"Letter.pages"}, {"Budget.numbers"}}, true}, {"Pictures", {{"Lisbon"}, {"Porto"}}, true}, {"Read me.txt"}};
        auto tree = List(OutlineItems(folders, [](const Folder& f) { return f.name; }, [](const Folder& f) { return f.folder ? &f.inside : nullptr; },
                                      [](const Folder& f) { return HStack(Center, 6, SymbolImage(f.folder ? "folder"_symbol : "document"_symbol), Text(f.name)); }),
                         Binding(file), {.expanded = open});
        return Page(VStack(Leading, 20, std::move(mail).Frame({.height = 250.0}),
                           HStack(Top, 20, std::move(tree).Frame({.height = 220.0}), VStack(Leading, 20, std::move(plain).Frame({.height = 100.0}), std::move(bordered).Frame({.height = 100.0})))));
    }
};

// The places of a disk, a column for each folder.
struct ColumnsPage {
    State<std::vector<std::string>> path = std::vector<std::string>{"Pictures", "Lisbon"};
    static std::vector<BrowserItem> Inside(const std::string& folder) {
        static const std::map<std::string, std::vector<std::string>> folders = {{"", {"Documents", "Music", "Pictures", "Read me.txt"}},
                                                                                {"Documents", {"Budget.numbers", "Letter.pages", "Projects"}},
                                                                                {"Projects", {"Kitchen", "Notes.txt"}},
                                                                                {"Kitchen", {"Plan.pdf", "Tiles.jpg"}},
                                                                                {"Music", {}},
                                                                                {"Pictures", {"Lisbon", "Porto"}},
                                                                                {"Lisbon", {"Bridge.jpg", "River.jpg", "Tram.jpg"}},
                                                                                {"Porto", {"Cellar.jpg"}}};
        std::vector<BrowserItem> items;
        for (const std::string& name : folders.at(folder)) {
            BrowserItem item{.id = name, .title = name, .symbol = "document"_symbol};
            if (folders.contains(name)) item.symbol = "folder"_symbol, item.children = [name] { return Inside(name); };
            items.push_back(std::move(item));
        }
        return items;
    }
    Element body() {
        std::string chosen;
        for (const std::string& each : *path) chosen += (chosen.empty() ? "" : " / ") + each;
        return VStack(Leading, 12, ColumnBrowser(Inside(""), path, {.title = "Disk", .columnWidth = 160}).Frame({.width = 440, .height = 260}), Text(chosen)).Padding(20.0);
    }
};

// A grid of labels and controls, tiles of the grid's own columns, views lined up by a guide of their own, a strip of parts of what shows.
struct GridsPage {
    State<bool> wifi = true, sync = false;
    State<double> volume = 0.6;
    Element body() {
        const auto label = [](const char* text) { return Text(text).GridColumnAlignment(Trailing); };
        auto form = Grid({.alignment = {Leading, FirstTextBaseline}, .horizontalSpacing = 10.0, .verticalSpacing = 10.0},
                         GridRow(label("Name:"), Text("Glassier")),
                         GridRow(label("Built with:"), Text("C++ and Vulkan")),
                         GridRow(label("Wi-Fi:"), Switch(wifi)),
                         Divider(),
                         GridRow(label("Notes:"), Components::BoldText("Grid, GridRow and guides"))).FixedSize(false, true);
        const auto tile = [](std::size_t i) {
            const float hue = static_cast<float>(i % 8) / 8.0f;
            return Shape(ShapeKind::RoundedRectangle, Color{0.3f + 0.6f * hue, 0.45f, 0.95f - 0.6f * hue, 1.0f}, 8.0);
        };
        auto tiles = Grid({.horizontalSpacing = 8.0, .verticalSpacing = 8.0}, GridRow(tile(0), tile(1), tile(2)), GridRow(tile(3).GridCellColumns(2), tile(4)), GridRow(tile(5), tile(6).GridCellColumns(2)));
        // The knobs stand on one line of the program's own, wherever they are in their columns.
        static const Runtime::VerticalAlignment Knob = Runtime::NewVerticalAlignment([](const ViewDimensions& d) { return d[Runtime::VerticalAlignment::Center]; });
        const auto column = [tile](std::size_t i, int above, int below) {
            std::vector<Element> parts;
            for (int k = 0; k < above; ++k) parts.push_back(Text("above", 11.0, HierarchicalLevel::Secondary));
            parts.push_back(tile(i).Frame({.width = 44.0, .height = 24.0}).AlignmentGuide(Knob, [](const ViewDimensions& d) { return d[Runtime::VerticalAlignment::Center]; }));
            for (int k = 0; k < below; ++k) parts.push_back(Text("below", 11.0, HierarchicalLevel::Secondary));
            return Runtime::VStack({.spacing = 4.0}, std::move(parts));
        };
        auto guided = HStack(Knob, 16, column(0, 2, 0), column(2, 0, 3), column(5, 1, 1));
        auto strip = ScrollContainer{{.horizontal = true, .vertical = false},
                                     LazyHStack({.spacing = 10.0}, {ForEach(12, [tile](std::size_t i) { return tile(i).ContainerRelativeFrame({.count = 3, .spacing = 10.0}); })})};
        return Page(VStack(Leading, 20, HStack(Top, 24, std::move(form), std::move(tiles).Frame({.width = 220.0, .height = 130.0})), std::move(guided), Element(std::move(strip)).Frame({.height = 60.0})));
    }
};

// Views that answer to a tap, two taps, a press held, a drag, the pointer over them and the other button.
struct GesturesPage {
    State<int> taps = 0, doubles = 0, holds = 0;
    State<int> turn = 15;
    State<bool> over = false, held = false, grown = false;
    State<double> size = 1.0, angle = 0.0;        // as two fingers left the tile
    State<double> pinch = 1.0, twist = 0.0;       // while they are on it
    State<Point> at = Point{}, moved = Point{};
    State<std::string> chosen = std::string("nothing yet");
    Element body() {
        const auto tile = [](Color color, std::string title, std::string state) {
            return Element(Shape(ShapeKind::RoundedRectangle, color, 12.0))
                .Overlay(VStack(Center, 2, Components::SemiboldText(std::move(title)), Text(std::move(state), 11.0, HierarchicalLevel::Secondary)))
                .Frame({.width = 150.0, .height = 80.0});
        };
        const Color blue{0.35f, 0.6f, 1.0f, 0.5f}, green{0.3f, 0.8f, 0.45f, 0.5f}, orange{1.0f, 0.65f, 0.2f, 0.5f}, pink{1.0f, 0.4f, 0.6f, 0.5f};
        const auto move = [*this](Point to) { Runtime::WithAnimation(Runtime::Animation::Default(), [&] { at = to; }); };
        auto tapped = tile(blue, "Tap", std::format("{} taps, {} double", *taps, *doubles))
                          .OnTapGesture([*this] { doubles.Update([](int& n) { ++n; }); }, 2)
                          .OnTapGesture([*this] { taps.Update([](int& n) { ++n; }); });
        auto pressed = tile(*held ? orange : green, "Hold", std::format("{} times", *holds))
                           .OnLongPressGesture([*this] { holds.Update([](int& n) { ++n; }); }, {}, [*this](bool now) { held = now; });
        auto hovered = tile(*over ? pink : blue, "Hover", *over ? "over it" : "away").OnHover([*this](bool now) { over = now; }).Help("A tile that knows when the pointer is over it");
        auto dragged = tile(green, "Drag me", std::format("{:.0f}, {:.0f}", at->x + moved->x, at->y + moved->y))
                           .Offset(at->x + moved->x, at->y + moved->y)
                           .Gesture(DragGesture(2.0)
                                        .Updating(moved, std::function([](const DragValue& value, Point& state) { state = value.Translation(); }))
                                        .OnEnded([*this, move](const DragValue& value) {
                                            at.Update([&](Point& p) { p = {p.x + value.Translation().x, p.y + value.Translation().y}; });
                                            if (std::hypot(at->x, at->y) < 20.0) move({});
                                        }));
        const auto choose = [*this](const char* title) {
            MenuItem item = Titled(title);
            item.action = [*this, title] { chosen = std::string(title); };
            return item;
        };
        auto menu = tile(orange, "Right click", *chosen).ContextMenu({choose("Copy"), choose("Duplicate"), MenuItem::Separator(), choose("Move to Trash")});
        // Drawn elsewhere than it is laid out, and pressed where it is drawn.
        const auto grow = [*this] { Runtime::WithAnimation(Runtime::Animation::Default(), [&] { grown.Update([](bool& b) { b = !b; }); }); };
        auto scaled = tile(pink, "Press to grow", *grown ? "1.2 of its size" : "0.8 of its size").OnTapGesture(grow).ScaleEffect(*grown ? 1.2 : 0.8);
        auto turned = tile(orange, "Press to turn", std::format("{} degrees", *turn)).OnTapGesture([*this] {
            Runtime::WithAnimation(Runtime::Animation::Default(), [&] { turn.Update([](int& n) { n += 15; }); });
        }).RotationEffect(*turn);
        auto button = Components::PushButton("In a turned view", [*this] { taps.Update([](int& n) { ++n; }); }).RotationEffect(-*turn);
        const double scale = std::clamp(*size * *pinch, 0.5, 2.0), degrees = *angle + *twist;
        auto fingers = tile(blue, "Two fingers", std::format("{:.2f}, {:.0f} degrees", scale, degrees))
                           .Gesture(MagnifyGesture().OnChanged([*this](const TransformValue& v) { pinch = v.magnification; }).OnEnded([*this, scale](const TransformValue&) { size = scale, pinch = 1.0; }))
                           .Gesture(RotateGesture().OnChanged([*this](const TransformValue& v) { twist = v.rotation; }).OnEnded([*this, degrees](const TransformValue&) { angle = degrees, twist = 0.0; }))
                           .ScaleEffect(scale)
                           .RotationEffect(degrees);
        return Page(VStack(Leading, 20, HStack(Top, 12, std::move(tapped), std::move(pressed), std::move(hovered)), HStack(Center, 12, std::move(menu), std::move(dragged), std::move(button)),
                           HStack(Center, 40, std::move(scaled), std::move(turned), std::move(fingers)).Padding(24.0)));
    }
};

// The controls as an iPhone has them, and the sizes its person may read at.
struct PhonePage {
    State<bool> on = true, off = false;
    State<double> value = 0.4, count = 3.0;
    State<int> segment = 0, presses = 0;
    State<double> type = 3.0;   // DynamicTypeSize::Large
    Element body() {
        const auto press = [*this] { presses.Update([](int& n) { ++n; }); };
        auto switches = HStack(Center, 16, Switch(on), Switch(off), Switch(true).Disabled());
        auto slider = HStack(Center, 16, SliderControl(value).Frame({.width = 260.0}), Text(std::format("{:.0f}%", *value * 100.0)));
        auto stepper = HStack(Center, 16, Stepper(count, 0.0, 30.0), Text(std::format("{:.0f}", *count)));
        auto segments = SegmentedControl({"Day", "Week", "Month"}, segment).Frame({.width = 320.0});
        auto sizes = HStack(Center, 12, PushButton("Small", press).ControlSize(ControlSize::Small), PushButton("Regular", press), PushButton("Large", press, true).ControlSize(ControlSize::Large),
                            PushButton("Off").Disabled());
        auto glass = HStack(Center, 12, ActionButton("Glass", press), ActionButton("Add", "plus"_symbol, press), Text(std::format("{} presses", *presses))).ButtonStyle(GlassStyle);
        const auto size = static_cast<DynamicTypeSize>(static_cast<int>(*type));
        auto words = VStack(Leading, 4, Text("Large Title").Font(Font::LargeTitle()), Text("Headline").Font(Font::Headline()), Text("Body").Font(Font::Body()),
                            Text("Footnote").Font(Font::Footnote()))
                         .DynamicTypeSize(size);
        auto text = HStack(Top, 24, std::move(words), HStack(Center, 10, Text("Text size").FixedSize(true, true), Stepper(type, 0.0, 11.0)));
        return Page(VStack(Leading, 18, std::move(switches), std::move(slider), std::move(stepper), std::move(segments), std::move(sizes), std::move(glass), std::move(text)))
            .Environment<InterfaceIdiomKey>(InterfaceIdiom::Phone);
    }
};

// Pages across with a dot for each, and the control alone: with its platter, and with more pages than it has room for.
struct PagesPage {
    State<int> shown = 0, many = 4, two = 0;
    Element body() {
        std::vector<Element> pages;
        int number = 0;
        for (const Color& colour : {Color{0.20f, 0.45f, 0.95f, 1.0f}, Color{0.62f, 0.32f, 0.90f, 1.0f}, Color{0.95f, 0.36f, 0.42f, 1.0f}, Color{0.16f, 0.62f, 0.46f, 1.0f}})
            pages.push_back(Text(std::format("Page {}", ++number)).Font(Font::LargeTitle()).ForegroundStyle(Color{1.0f, 1.0f, 1.0f, 1.0f})
                                .Frame({.maxWidth = std::numeric_limits<double>::infinity(), .maxHeight = std::numeric_limits<double>::infinity()}).Background(Shape(ShapeKind::Rectangle, colour)));
        auto paged = PagedTabView(std::move(pages), shown).Frame({.width = 360.0, .height = 220.0}).ClipShape(ButtonBorderShape::RoundedRectangle(20.0));
        auto alone = HStack(Center, 24, PageControl(20, many, PageControlBackground::Prominent).Frame({.width = 200.0}), Text(std::format("{} of 20", *many + 1)));
        auto pair = HStack(Center, 24, PageControl(2, two, PageControlBackground::Prominent), Text(std::format("{} of 2", *two + 1)));
        return Page(VStack(Leading, 24, std::move(paged), std::move(alone), std::move(pair))).Environment<InterfaceIdiomKey>(InterfaceIdiom::Phone);
    }
};

// A screen as an iPhone has it, with a bar of tabs at its foot that becomes small as the page under it scrolls down.
struct TabBarPage {
    State<int> tab = 0;
    State<bool> accessory = false;
    Element Rows(int first) {
        std::vector<Element> rows;
        const Color colours[] = {{0.95f, 0.36f, 0.42f, 1.0f}, {0.98f, 0.62f, 0.20f, 1.0f}, {0.20f, 0.70f, 0.48f, 1.0f}, {0.20f, 0.45f, 0.95f, 1.0f}, {0.62f, 0.32f, 0.90f, 1.0f}};
        for (int i = 0; i < 20; ++i)
            rows.push_back(HStack(Center, 14, Shape(ShapeKind::RoundedRectangle, colours[(i + first) % 5], 12.0).Frame({.width = 64.0, .height = 64.0}), Text(std::format("Row {}", i + 1)), Spacer())
                               .Padding(10.0).Id(std::to_string(i)));
        return Element(ScrollContainer{{}, VStack({.alignment = Leading, .spacing = 4.0}, std::move(rows)).Padding(10.0)}).ScrollIndicators(Runtime::ScrollIndicatorVisibility::Hidden);
    }
    Element body() {
        TabViewOptions options{.minimize = TabBarMinimizeBehavior::OnScrollDown};
        if (*accessory) options.accessory = HStack(Center, 10, SymbolImage("music.note"_symbol), Text("Now playing").LineLimit(1), Spacer(), SymbolImage("play.fill"_symbol));
        auto screen = TabView({{"Home", "house.fill"_symbol, Rows(0)}, {"Library", "square.stack.fill"_symbol, Rows(1), "3"}, {"Radio", "dot.radiowaves.left.and.right"_symbol, Rows(2)}, {"Profile", "person.fill"_symbol, Rows(3)}},
                              tab, std::move(options))
                          .Environment<InterfaceIdiomKey>(InterfaceIdiom::Phone)
                          .Frame({.width = 393.0, .height = 480.0});
        return Page(VStack(Leading, 14, HStack(Center, 10, Switch(accessory), Text("Accessory")),
                           std::move(screen).ClipShape(ButtonBorderShape::RoundedRectangle(36.0)).Border(Color{0.5f, 0.5f, 0.5f, 0.35f}, 1.0)));
    }
};

// What an iPhone's screen presents: sheets that follow a finger from one height to another, a cover, an alert and a menu of actions.
struct SheetsPage {
    State<bool> heights = false, tall = false, second = false, map = false, cover = false, alert = false, menu = false;
    State<PresentationDetent> detent = PresentationDetent::Medium();
    static Element Row(std::string title, std::function<void()> action) {
        return PushButton(std::move(title), std::move(action)).ControlSize(ControlSize::Large);
    }
    static Element Songs(std::string title, std::vector<Element> first = {}) {
        std::vector<Element> rows = std::move(first);
        for (int i = 0; i < 24; ++i) rows.push_back(Text(std::format("Song {}", i + 1)).Padding(Runtime::EdgeInsets{11.0, 0.0, 11.0, 0.0}).Id(std::to_string(i)));
        return VStack({.alignment = Center, .spacing = 0.0}, {Text(std::move(title)).Font(Font::Headline()).Padding(Runtime::EdgeInsets{24.0, 0.0, 12.0, 0.0}),
                       Element(ScrollContainer{{}, VStack({.alignment = Leading, .spacing = 0.0}, std::move(rows)).Padding(Runtime::EdgeInsets{0.0, 20.0, 16.0, 20.0}).Frame({.maxWidth = std::numeric_limits<double>::infinity(), .alignment = Runtime::Alignment::Leading()})})});
    }
    Element body() {
        const auto open = [](State<bool> which) { return [which]() mutable { which = true; }; };
        std::vector<Element> rows;
        rows.push_back(Row("Sheet with Two Heights", open(heights)).Id("heights"));
        rows.push_back(Row("Tall Sheet", open(tall)).Id("tall"));
        rows.push_back(Row("Sheet over a Live Page", open(map)).Id("map"));
        rows.push_back(Row("Full Screen Cover", open(cover)).Id("cover"));
        rows.push_back(Row("Alert", open(alert)).Id("alert"));
        rows.push_back(Row("Actions", open(menu)).Id("menu")
                           .ConfirmationDialog("Delete this album?", menu, {{"Remove from Library", [] {}, AlertButtonRole::Destructive}, {"Remove Download", [] {}}, {"Cancel", [] {}, AlertButtonRole::Cancel}}));
        auto root = VStack({.alignment = Center, .spacing = 12.0}, std::move(rows)).Padding(24.0).Frame({.maxWidth = std::numeric_limits<double>::infinity(), .maxHeight = std::numeric_limits<double>::infinity()})
                        .Sheet(heights, Songs("Playing Next").PresentationDetents({PresentationDetent::Medium(), PresentationDetent::Large()}, detent))
                        .Sheet(tall, Songs("Album", {Row("Another Sheet", open(second)).Id("another")}).Sheet(second, Songs("On Top")))
                        .Sheet(map, Songs("Nearby").PresentationDetents({PresentationDetent::Height(80.0), PresentationDetent::Medium(), PresentationDetent::Large()}).PresentationBackgroundInteraction(PresentationDetent::Medium()).InteractiveDismissDisabled())
                        .FullScreenCover(cover, VStack(Center, 16, Text("The Whole Screen").Font(Font::Title()), Row("Done", [cover = cover]() mutable { cover = false; }).Frame({.width = 160.0})))
                        .Alert("Remove this song?", alert, {{"Cancel", [] {}, AlertButtonRole::Cancel}, {"Remove", [] {}, AlertButtonRole::Destructive}}, "It stays in your other playlists.");
        const bool dark = Runtime::Env<AppearanceKey>() == Appearance::Dark;
        auto screen = Element(PhoneScreen{.content = std::move(root).Background(Shape(ShapeKind::Rectangle, dark ? Color{0.0f, 0.0f, 0.0f, 1.0f} : Color{1.0f, 1.0f, 1.0f, 1.0f})), .safeArea = {24.0, 0.0, 20.0, 0.0}, .cornerRadius = 46.0})
                          .Frame({.width = 393.0, .height = 520.0});
        return Page(std::move(screen).ClipShape(ButtonBorderShape::RoundedRectangle(46.0)).Padding(1.0).Background(Shape(ShapeKind::RoundedRectangle, Color{0.5f, 0.5f, 0.5f, 0.35f}, 47.0)));
    }
};

// An iPhone's lists: the sections on boxes with links, switches and a count; one that is edited; and names under letters.
// Stands for what a program would fetch: what waits is called after two seconds.
struct Fetching final : Runtime::InputHandler {
    std::function<void()> done;
    std::optional<double> due;
    bool Contains(Point, Size) const override { return false; }
    std::optional<double> Wake(double now) override {
        if (!done) return std::nullopt;
        if (!due) due = now + 2.0;
        if (now < *due) return due;
        due.reset(), std::exchange(done, nullptr)();
        return std::nullopt;
    }
};

struct PhoneListsPage {
    struct Topic {
        std::string name;
        bool operator==(const Topic&) const = default;
    };
    State<int> shown = 0;
    State<NavigationPath> path = NavigationPath();
    State<bool> airplane = false, editing = false, choosing = false;
    State<std::vector<std::string>> songs = std::vector<std::string>{"Morning Light", "Paper Boats", "Slow Tide", "Northbound", "Glass Garden", "Second Sun"};
    State<std::set<std::string>> chosen = std::set<std::string>{};
    State<std::shared_ptr<Fetching>> fetching = std::make_shared<Fetching>();
    static Element Icon(const std::string& symbol, const Color& color) {
        return SymbolImage(symbol, 16.0, Color{1.0f, 1.0f, 1.0f, 1.0f}).Frame({.width = 30.0, .height = 30.0}).Background(Shape(ShapeKind::RoundedRectangle, color, 8.0)).Padding(Runtime::EdgeInsets{-4.0, 0.0, -4.0, 0.0});
    }
    static Element Titled(const std::string& symbol, const Color& color, const std::string& title, std::vector<Element> after = {}) {
        std::vector<Element> parts{Icon(symbol, color).Id("icon"), Text(title).AlignmentGuide(ListRowSeparatorLeading(), [](const Runtime::ViewDimensions&) { return 0.0; }).Id("title"), Spacer().Id("room")};
        for (Element& e : after) parts.push_back(std::move(e));
        return HStack({.alignment = Center, .spacing = 14.0}, std::move(parts));
    }
    Element Settings() const {
        const Color orange{1.0f, 0.58f, 0.0f, 1.0f}, blue{0.0f, 0.48f, 1.0f, 1.0f}, green{0.2f, 0.78f, 0.35f, 1.0f}, grey{0.56f, 0.56f, 0.58f, 1.0f};
        const auto link = [](const std::string& symbol, const Color& color, const std::string& title, const std::string& value = {}) {
            std::vector<Element> after;
            if (!value.empty()) after.push_back(Text(value).ForegroundStyle(HierarchicalLevel::Secondary).Id("value"));
            return NavigationLink(Titled(symbol, color, title, std::move(after)), Topic{title});
        };
        const auto section = [](std::vector<Element> rows, std::optional<Element> header = {}, std::optional<Element> footer = {}) {
            const std::size_t count = rows.size();
            return Runtime::LazySection{.header = std::move(header), .count = count, .row = [rows = std::move(rows)](std::size_t i) { return rows[i]; }, .footer = std::move(footer)};
        };
        return List({section({Titled("airplane"_symbol, orange, "Airplane Mode", {Switch(airplane).Id("switch")}), link("wifi"_symbol, blue, "Wi-Fi", "Home"), link("antenna.radiowaves.left.and.right"_symbol, green, "Cellular")}),
                     section({link("gearshape"_symbol, grey, "General"), link("hand.raised"_symbol, blue, "Privacy")}, Text("Device"), Text("What the phone knows of you stays on it.")),
                     section({link("bell"_symbol, Color{1.0f, 0.23f, 0.19f, 1.0f}, "Notifications"), link("speaker.wave.2"_symbol, Color{1.0f, 0.18f, 0.33f, 1.0f}, "Sounds"), link("moon"_symbol, Color{0.35f, 0.34f, 0.84f, 1.0f}, "Focus")})})
            .NavigationTitle("Settings");
    }
    Element Songs() const {
        ListOptions options{.allowsMultipleSelection = true, .style = ListStyle::InsetGrouped, .editing = *editing};
        if (*choosing) options.selection = chosen;
        else options.remove = [songs = songs](const std::set<std::string>& ids) mutable {
            std::vector<std::string> left = *songs;
            std::erase_if(left, [&](const std::string& s) { return ids.contains(s); });
            songs = left;
        };
        return List({Runtime::ForEach(*songs, [](const std::string& s) { return s; }, [](const std::string& s) {
                        return Text(s).SwipeActions(HorizontalEdge::Leading, {{.title = "Play", .symbol = "play.fill"_symbol, .tint = Color{0.35f, 0.34f, 0.84f, 1.0f}}});
                    }).OnMove([songs = songs](const std::vector<std::size_t>& from, std::size_t to) mutable {
                        std::vector<std::string> next = *songs;
                        Runtime::Move(next, from, to);
                        songs = next;
                    })}, std::move(options))
            .Overlay(Area(*fetching))
            .Refreshable([own = *fetching](std::function<void()> done) { own->done = std::move(done); })
            .NavigationTitle("Songs")
            .WindowToolbar({ToolbarSymbolItem("checklist"_symbol, [choosing = choosing]() mutable { choosing = !*choosing; }, false, "Select"), ToolbarSymbolItem("pencil"_symbol, [editing = editing]() mutable { editing = !*editing; }, false, "Edit")});
    }
    static Element Names() {
        static const std::vector<std::string> all{"Ada", "Alan", "Anton", "Bea", "Bruno", "Carla", "Cleo", "Dario", "Dora", "Edith", "Elio", "Flora", "Gael", "Greta", "Hugo", "Ines", "Ivo", "Jonas", "Julia", "Karin", "Lena", "Luca", "Mara", "Milo", "Nina", "Otto", "Paula", "Quim", "Rosa", "Sofia", "Theo", "Uma", "Vera", "Walter", "Xenia", "Yara", "Zeno"};
        std::vector<Runtime::LazySection> sections;
        std::vector<std::string> letters;
        for (std::size_t i = 0; i < all.size();) {
            std::vector<std::string> names;
            for (const char letter = all[i][0]; i < all.size() && all[i][0] == letter; ++i) names.push_back(all[i]);
            letters.push_back(names.front().substr(0, 1));
            sections.push_back(Runtime::ForEach(std::move(names), [](const std::string& s) { return s; }, [](const std::string& s) { return Text(s); }).Section(Text(letters.back())));
        }
        return List(std::move(sections), {.style = ListStyle::Plain, .indexLabel = [letters](std::size_t i) { return letters[i]; }}).NavigationTitle("Names").NavigationBarTitleDisplayMode(TitleDisplayMode::Inline);
    }
    Element body() {
        const bool dark = Runtime::Env<AppearanceKey>() == Appearance::Dark;
        Element root = *shown == 0 ? Settings().Id("settings") : *shown == 1 ? Songs().Id("songs") : Names().Id("names");
        auto screen = Element(NavigationStack{.root = std::move(root), .path = path, .destinations = {Destination<Topic>([](const Topic& topic) {
                                  return List({Runtime::ForEach(std::vector<std::string>{"First", "Second", "Third"}, [](const std::string& s) { return s; }, [](const std::string& s) { return Text(s); })}).NavigationTitle(topic.name).NavigationBarTitleDisplayMode(TitleDisplayMode::Inline);
                              })}})
                          .Environment<InterfaceIdiomKey>(InterfaceIdiom::Phone)
                          .Frame({.width = 393.0, .height = 560.0});
        auto phone = std::move(screen).Padding(Runtime::EdgeInsets{12.0, 0.0, 0.0, 0.0}).Background(Shape(ShapeKind::Rectangle, dark ? Color{0.0f, 0.0f, 0.0f, 1.0f} : *shown == 2 ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.949f, 0.949f, 0.969f, 1.0f}));
        return Page(VStack(Center, 14, SegmentedControl({"Settings", "Songs", "Names"}, shown).Frame({.width = 260.0}),
                           std::move(phone).ClipShape(ButtonBorderShape::RoundedRectangle(36.0)).Padding(1.0).Background(Shape(ShapeKind::RoundedRectangle, Color{0.5f, 0.5f, 0.5f, 0.35f}, 37.0))));
    }
};

// An iPhone's screen of a stack of pages: the large title goes up with the page, and a finger to the right goes back.
struct NavigationPage {
    struct Album {
        int number;
        bool operator==(const Album&) const = default;
    };
    State<NavigationPath> path = NavigationPath();
    static Color Tint(int i) {
        const Color colours[] = {{0.95f, 0.36f, 0.42f, 1.0f}, {0.98f, 0.62f, 0.20f, 1.0f}, {0.20f, 0.70f, 0.48f, 1.0f}, {0.20f, 0.45f, 0.95f, 1.0f}, {0.62f, 0.32f, 0.90f, 1.0f}};
        return colours[i % 5];
    }
    static Element Rows(std::vector<Element> rows) {
        return Element(ScrollContainer{{}, VStack({.alignment = Leading, .spacing = 4.0}, std::move(rows)).Padding(Runtime::EdgeInsets{4.0, 16.0, 16.0, 16.0})}).ScrollIndicators(Runtime::ScrollIndicatorVisibility::Hidden);
    }
    static Element AlbumPage(const Album& album) {
        std::vector<Element> rows;
        rows.push_back(Shape(ShapeKind::RoundedRectangle, Tint(album.number), 16.0).Frame({.height = 220.0}).Id("cover"));
        for (int i = 0; i < 12; ++i) rows.push_back(Text(std::format("Song {}", i + 1)).Padding(Runtime::EdgeInsets{10.0, 0.0, 10.0, 0.0}).Id(std::to_string(i)));
        return Rows(std::move(rows)).NavigationTitle(std::format("Album {}", album.number + 1)).NavigationBarTitleDisplayMode(TitleDisplayMode::Inline)
            .WindowToolbar({ToolbarSymbolItem("heart"_symbol, [] {}, false, "Love"), ToolbarMenuItem("ellipsis"_symbol, {Titled("Share"), Titled("Copy")}, false, "More")});
    }
    Element body() {
        std::vector<Element> rows;
        for (int i = 0; i < 20; ++i)
            rows.push_back(NavigationLink(HStack(Center, 14, Shape(ShapeKind::RoundedRectangle, Tint(i), 12.0).Frame({.width = 64.0, .height = 64.0}), Text(std::format("Album {}", i + 1)), Spacer()).Padding(Runtime::EdgeInsets{6.0, 0.0, 6.0, 0.0}), Album{i}).Id(std::to_string(i)));
        auto root = Rows(std::move(rows)).NavigationTitle("Library").WindowToolbar({ToolbarSymbolItem("plus"_symbol, [] {}, false, "Add")});
        auto screen = Element(NavigationStack{.root = std::move(root), .path = path, .destinations = {Destination<Album>([](const Album& album) { return AlbumPage(album); })}})
                          .Environment<InterfaceIdiomKey>(InterfaceIdiom::Phone)
                          .Frame({.width = 393.0, .height = 508.0});
        // What an iPhone's status bar leaves over the buttons.
        const bool dark = Runtime::Env<AppearanceKey>() == Appearance::Dark;
        auto phone = std::move(screen).Padding(Runtime::EdgeInsets{12.0, 0.0, 0.0, 0.0}).Background(Shape(ShapeKind::Rectangle, dark ? Color{0.0f, 0.0f, 0.0f, 1.0f} : Color{1.0f, 1.0f, 1.0f, 1.0f}));
        return Page(std::move(phone).ClipShape(ButtonBorderShape::RoundedRectangle(36.0)).Padding(1.0).Background(Shape(ShapeKind::RoundedRectangle, Color{0.5f, 0.5f, 0.5f, 0.35f}, 37.0)));
    }
};

// Cards go from one box to the other, texts and files come from other programs, and a card's name goes to them.
struct DragPage {
    struct Card {
        std::string name;
    };
    State<std::vector<std::string>> wanted = std::vector<std::string>{"Milk", "Bread", "Apples"}, done = std::vector<std::string>{"Coffee"};
    State<int> over = 0;
    State<std::string> told = std::string("Drop a text or a file here");
    Element body() {
        const Color blue{0.35f, 0.6f, 1.0f, 0.5f}, grey{0.5f, 0.5f, 0.5f, 0.12f}, lit{0.35f, 0.6f, 1.0f, 0.25f};
        const auto box = [&, this](int which, std::string title, State<std::vector<std::string>> mine, State<std::vector<std::string>> other) {
            std::vector<Element> cards = {Components::SemiboldText(std::move(title))};
            for (const std::string& name : *mine)
                cards.push_back(Text(name).Padding(8.0).Frame({.width = 150.0}).Background(Shape(ShapeKind::RoundedRectangle, blue, 8.0)).Draggable([name] {
                    Runtime::Transfer transfer = Runtime::Carrying(Card{name});
                    transfer.text = name;
                    return transfer;
                }).Id(name));
            return VStack({.alignment = Center, .spacing = 8.0}, std::move(cards))
                .Padding(12.0)
                .Frame({.width = 190.0, .height = 230.0, .alignment = Runtime::Alignment::Top()})
                .Background(Shape(ShapeKind::RoundedRectangle, *over == which ? lit : grey, 12.0))
                .DropDestination<Card>(
                    [mine, other](const std::vector<Card>& dropped, Point) mutable {
                        Runtime::WithAnimation(Runtime::Animation::Default(), [&] {
                            for (const Card& card : dropped) {
                                other.Update([&](std::vector<std::string>& all) { std::erase(all, card.name); });
                                mine.Update([&](std::vector<std::string>& all) { std::erase(all, card.name), all.push_back(card.name); });
                            }
                        });
                        return true;
                    },
                    [over = over, which](bool now) mutable { over = now ? which : 0; });
        };
        auto zone = Text(*told)
                        .Frame({.width = 392.0, .height = 80.0})
                        .Background(Shape(ShapeKind::RoundedRectangle, *over == 3 ? lit : grey, 12.0))
                        .DropsOf([](const Runtime::Transfer& t) { return t.text || !t.files.empty(); },
                                 [told = told](const Runtime::Transfer& t, Point) mutable { return told = !t.files.empty() ? std::format("{} files, the first {}", t.files.size(), t.files.front()) : *t.text, true; },
                                 [over = over](bool now) mutable { over = now ? 3 : 0; });
        return Page(VStack(Leading, 12, HStack(Top, 12, box(1, "To buy", wanted, done), box(2, "Bought", done, wanted)), std::move(zone)));
    }
};

// Groups that open and close, and views whose divider is dragged.
struct GroupsPage {
    State<bool> general = true, more = false, shown = true;
    State<int> way = 0;
    Element body() {
        const auto line = [](const char* text) { return Text(text, 13.0, HierarchicalLevel::Secondary).Padding(3.0); };
        auto groups = VStack(Leading, 4, DisclosureGroup("General", general, {line("Name: Glassier"), line("Kind: a kit"), DisclosureGroup("More", more, {line("One inside another")}).Frame({.width = 160.0})}),
                             DisclosureGroup("Closed at first", {line("Now it shows")}), DisclosureGroup("Disabled", {line("Never")}).Disabled())
                          .Frame({.width = 200.0, .height = 190.0, .alignment = Runtime::Alignment::Top()});
        const auto pane = [](const char* text, double least, double most) {
            Runtime::FlexFrameOptions frame;
            frame.minWidth = least, frame.maxWidth = most, frame.minHeight = 30.0, frame.maxHeight = std::numeric_limits<double>::infinity();
            return Text(text).Frame(frame);
        };
        auto split = HSplitView({pane("90 to 220", 90.0, 220.0), VSplitView({pane("Above", 60.0, 2000.0), pane("Below", 60.0, 2000.0)}).LayoutPriority(1.0)})
                         .Frame({.width = 480.0, .height = 150.0})
                         .Background(Shape(ShapeKind::RoundedRectangle, Color{0.5f, 0.5f, 0.5f, 0.12f}, 10.0));
        using Runtime::Transition;
        const Transition ways[] = {Transition::Opacity(), Transition::Move(Edge::Bottom).Combined(Transition::Opacity()), Transition::Push(Edge::Trailing), Transition::Scale(0.5).Combined(Transition::Opacity())};
        std::vector<Element> tile;
        if (*shown) tile.push_back(Text("Comes and goes").Frame({.width = 130.0, .height = 60.0}).Background(Shape(ShapeKind::RoundedRectangle, Color{0.35f, 0.6f, 1.0f, 0.5f}, 12.0)).Transition(ways[*way]));
        auto toggle = [*this] { Runtime::WithAnimation(Runtime::Animation::Default(), [&] { shown.Update([](bool& b) { b = !b; }); }); };
        auto boxes = HStack(Top, 16, GroupBox("In a group box", {line("One line and another"), PushButton("A button", [] {})}), GroupBox({line("Without a label")}));
        auto coming = VStack(Leading, 12, SegmentedControl({"Fade", "Move", "Push", "Scale"}, way), PushButton(*shown ? "Hide" : "Show", toggle), Runtime::VStack({}, std::move(tile)).Frame({.width = 160.0, .height = 80.0}));
        return Page(VStack(Leading, 20, HStack(Top, 24, std::move(groups), std::move(coming)), std::move(boxes), std::move(split)));
    }
};

struct ChoicesPage {
    State<int> view = 0, sort = 1, tab = 0;
    Element body() {
        std::vector<MenuItem> actions = {Titled("New Folder", {}, "Ctrl+N"),
                                         Titled("Share", {Titled("Mail"), Titled("Messages"), Titled("More", {Titled("Notes"), Titled("Reminders")})}),
                                         Titled("Move To", {Titled("Desktop"), Titled("Documents"), Titled("Downloads")}), MenuItem::Separator(), Titled("Delete")};
        std::vector<MenuItem> fonts;
        for (int i = 1; i <= 80; ++i) fonts.push_back(Titled(std::format("Typeface {}", i)));
        auto menus = HStack(Center, 10, PopUpButton({"Name", "Date Modified", "Size", "Kind", "Tags"}, sort), MenuButton("Actions", std::move(actions)),
                            MenuButton("Fonts", std::move(fonts)));
        const char* shown = *tab == 0 ? "General" : *tab == 1 ? "Advanced" : "Sharing";
        return Page(VStack(Leading, 20, SegmentedControl({"Day", "Week", "Month", "Year"}, view), Row("Sort by", std::move(menus)),
                           TabView({"General", "Advanced", "Sharing"}, tab, Text(std::format("{} settings", shown))).Frame({.width = 400, .height = 160})));
    }
};

struct TextPage {
    State<std::string> query = std::string(), city = std::string("Lisbon"), name = std::string(), sent = std::string("Nothing"), password = std::string("Glassier");
    State<std::vector<std::string>> recipients = std::vector<std::string>{"Ada Lovelace", "Grace Hopper"};
    State<std::string> notes = std::string("A text of many lines.\n\nIt breaks at words where it has no more room, and a word that is longer than a line goes on in the next one. Return begins another paragraph.\n\ta tab");
    Element body() {
        auto combos = HStack(Center, 10, ComboBox({"Amsterdam", "Berlin", "Lisbon", "London", "Madrid", "Paris", "Rome"}, city).Frame({.width = 160}),
                             ComboBox({"Amsterdam", "Berlin"}, "", {}, "Destination").Frame({.width = 130}),
                             ComboBox({}, "Locked").Disabled().Frame({.width = 90}));
        return Page(VStack(Leading, 20, EditedSearchField("Search", query), Row("City", std::move(combos)),
                           HStack(Center, 10, TextField("Name", name, {.submit = [*this] { sent = *name; }}).Frame({.width = 160}),
                                  TextField("Capsule", name, {.shape = Capsule}).Frame({.width = 130}),
                                  TextField("Locked", "", {}).Disabled().Frame({.width = 90})),
                           Row("Password", SecureField("Required", password).Frame({.width = 160})),
                           Row("Recipients", TokenField("Names", recipients).Frame({.width = 300})),
                           PlainTextField("Name", name, {.submit = [*this] { sent = *name; }}).Frame({.width = 200}),
                           PlainTextField("Locked", "", {}).Disabled().Frame({.width = 200}), Text(std::format("{} sent", *sent)).TextSelection(),
                           TextEditor(notes).Frame({.width = 300, .height = 110}).Clipped(6.0)));
    }
};

// What a modifier does to a tile of colours with a word on it, each beside the next.
struct EffectsPage {
    State<double> amount = 0.5;
    State<bool> turned = false;
    // A tile whose colours go across, with two views on it.
    static Element Tile() {
        auto colours = Canvas([](GraphicsContext& context, Size size) {
            context.Fill(Path::Rectangle({0, 0, size.width, size.height}), Gradient::Linear({{1.0f, 0.27f, 0.23f, 1.0f}, {1.0f, 0.84f, 0.04f, 1.0f}, {0.04f, 0.52f, 1.0f, 1.0f}}, {0, 0}, {size.width, 0}));
        });
        return ZStack(Center, std::move(colours), SymbolImage("bolt.fill"_symbol, 22, Color{1.0f, 1.0f, 1.0f, 1.0f})).Frame({.width = 76, .height = 48});
    }
    static Element Named(std::string name, Element view) { return VStack(Center, 6, std::move(view).Frame({.width = 84, .height = 56}), Text(std::move(name), 11, HierarchicalLevel::Secondary)); }
    // Two circles, one over the other.
    static Element Pair() {
        return HStack({Center, -14.0}, Shape(ShapeKind::Circle, Color{1.0f, 0.23f, 0.19f, 1.0f}), Shape(ShapeKind::Circle, Color{0.0f, 0.48f, 1.0f, 1.0f})).Frame({.width = 70, .height = 42});
    }
    static Element Blended(std::string name, BlendMode mode) {
        return Named(std::move(name), ZStack(Center, Tile(), Shape(ShapeKind::Circle, Color{0.2f, 0.7f, 0.5f, 1.0f}).Frame({.width = 40, .height = 40}).BlendMode(mode)));
    }
    Element body() {
        const Color black{0.0f, 0.0f, 0.0f, 0.5f}, line{1.0f, 0.58f, 0.0f, 1.0f};
        auto filters = HStack(Top, 12, Named("Plain", Tile()), Named("Saturation", Tile().Saturation(*amount * 2.0)), Named("Grayscale", Tile().Grayscale(*amount)), Named("Brightness", Tile().Brightness(*amount * 0.5)),
                              Named("Contrast", Tile().Contrast(*amount * 3.0)));
        auto colours = HStack(Top, 12, Named("Hue", Tile().HueRotation(*amount * 360.0)), Named("Invert", Tile().ColorInvert()), Named("Multiply", Tile().ColorMultiply(Color{0.6f, 1.0f, 0.6f, 1.0f})),
                              Named("Border", Tile().Border(line, 3)), Named("Mask", Tile().Mask(Text("MASK", 26))));
        auto groups = HStack(Top, 12, Named("Shadow", Tile().ClipShape(RoundedRectangle(10.0)).Shadow(black, 5, 0, 3)), Named("Each its own", Pair().Shadow(black, 4, 0, 3)),
                             Named("As one", Pair().CompositingGroup().Shadow(black, 4, 0, 3)), Named("Opacity", Pair().Opacity(0.5)), Named("Group", Pair().CompositingGroup().Opacity(0.5)));
        auto cuts = HStack(Top, 12, Named("Capsule", Tile().ClipShape(Capsule)), Named("Circle", Tile().ClipShape(Circle)),
                           Named("Outline", Tile().ClipShape([](Size size) { return Path().MoveTo({size.width * 0.5, 0}).LineTo({size.width, size.height}).LineTo({0, size.height}).Close(); })),
                           Named("Turned", Tile().Rotation3DEffect(*turned ? 50.0 : 0.0, {.x = 0, .y = 1})),
                           Named("Both ways", Tile().Shadow(black, 4, 0, 3).Rotation3DEffect(*turned ? 40.0 : 0.0, {.x = 1, .y = 1}).Saturation(*amount * 2.0)));
        auto blends = HStack(Top, 12, Blended("Multiply", BlendMode::Multiply), Blended("Screen", BlendMode::Screen), Blended("Overlay", BlendMode::Overlay), Blended("Difference", BlendMode::Difference),
                             Blended("Color", BlendMode::Color));
        auto knobs = HStack(Center, 16, Slider(amount).Frame({.width = 240}), PushButton("Turn", [*this] { WithAnimation(Animation::Default(), [&] { turned = !*turned; }); }));
        return Page(VStack(Leading, 18, std::move(knobs), std::move(filters), std::move(colours), std::move(groups), std::move(cuts), std::move(blends)));
    }
};

// The fonts, what is written of a text around it, labels and materials.
struct FontsPage {
    static Element Styles() {
        std::vector<Element> lines;
        for (const auto& [name, font] : std::vector<std::pair<std::string, Font>>{{"Large Title", Font::LargeTitle()}, {"Title", Font::Title()}, {"Title 2", Font::Title2()}, {"Title 3", Font::Title3()}, {"Headline", Font::Headline()},
                                                                                 {"Subheadline", Font::Subheadline()}, {"Body", Font::Body()}, {"Callout", Font::Callout()}, {"Footnote", Font::Footnote()}, {"Caption", Font::Caption()}, {"Caption 2", Font::Caption2()}})
            lines.push_back(HStack(FirstTextBaseline, 16.0, Text(name).Font(font).Frame({.width = 150, .alignment = Runtime::Alignment::Leading()}), Text(name).Font(font.Bold()).Frame({.width = 150, .alignment = Runtime::Alignment::Leading()}),
                                   Text(name).Font(font.Italic()).Frame({.width = 150, .alignment = Runtime::Alignment::Leading()})));
        return VStack({.alignment = Leading, .spacing = 4.0}, std::move(lines));
    }
    static Element Weights() {
        std::vector<Element> words;
        for (const FontWeight weight : {FontWeight::Ultralight, FontWeight::Thin, FontWeight::Light, FontWeight::Regular, FontWeight::Medium, FontWeight::Semibold, FontWeight::Bold, FontWeight::Heavy, FontWeight::Black})
            words.push_back(HStack(Center, 4, SymbolImage("bolt.circle"_symbol), Text("Ag")).FontWeight(weight));
        return HStack({.spacing = 10.0}, std::move(words)).Font(Font::System(15));
    }
    Element body() {
        const Color orange{1.0f, 0.58f, 0.0f, 1.0f}, blue{0.0f, 0.48f, 1.0f, 1.0f}, red{1.0f, 0.23f, 0.19f, 1.0f};
        auto rules = VStack(Leading, 8, HStack(Center, 18, Text("Underlined").Underline(), Text("In a colour").Underline(true, red), Text("Struck").Strikethrough(), Text("Kerning").Kerning(3), Text("Upper case").TextCase(TextCase::Uppercase)),
                            HStack(Center, 18, Text("0123 Mono").Monospaced(), Text("111 000").MonospacedDigit()));
        auto lines = Text("Two lines and the room between them, which is more than the font has.").LineSpacing(8).Frame({.width = 240}).Underline();
        const auto levels = [] { return HStack(Center, 10, SymbolImage("star.fill"_symbol), Text("Primary"), Text("Secondary", {}, HierarchicalLevel::Secondary), Text("Tertiary", {}, HierarchicalLevel::Tertiary)); };
        auto colours = VStack(Leading, 6, levels(), levels().ForegroundStyle(blue), levels().ForegroundStyle(orange, blue, red), levels().ForegroundStyle(HierarchicalLevel::Secondary));
        auto labels = HStack(Center, 24, Label("Lightning", "bolt.fill"_symbol), Label("Lightning", "bolt.fill"_symbol).LabelStyle(LabelStyle::IconOnly), Label("Lightning", "bolt.fill"_symbol).LabelStyle(LabelStyle::TitleOnly),
                             Label("Title", "folder"_symbol).Font(Font::Title()));
        const auto on = [](std::string name, FillMaterial material) { return Text(std::move(name)).Padding(10).Background(material, RoundedRectangle(8)); };
        auto materials = ZStack(Center, HStack(Center, 6, EffectsPage::Tile(), EffectsPage::Tile(), EffectsPage::Tile(), EffectsPage::Tile(), EffectsPage::Tile()),
                                VStack(Center, 8, HStack(Center, 10, on("Ultra thin", FillMaterial::UltraThin), on("Thin", FillMaterial::Thin), on("Regular", FillMaterial::Regular)), HStack(Center, 10, on("Thick", FillMaterial::Thick), on("Ultra thick", FillMaterial::UltraThick), on("Bar", FillMaterial::Bar))));
        return Page(VStack(Leading, 18, std::move(materials), std::move(labels), Weights(), std::move(rules), std::move(lines), std::move(colours), Styles()));
    }
};

// Colour wells over the one panel: the system's own, by size and by shape, and one with a look of the page's.
struct ColourPage {
    State<Color> colour = Color{0.0f, 0.53f, 1.0f, 1.0f}, second = Color{1.0f, 0.58f, 0.0f, 1.0f}, own = Color{0.2f, 0.78f, 0.35f, 1.0f}, faint = Color{0.69f, 0.32f, 0.87f, 0.5f};
    Element body() {
        return Page(VStack(Leading, 20, Row("Colour", ColorPicker(colour)), Row("Without opacity", ColorPicker(second, {.opacity = false})),
                           Row("Sizes", HStack(Center, 10, ColorPicker(colour).ControlSize(Mini), ColorPicker(colour).ControlSize(Small), ColorPicker(colour).ControlSize(Large))),
                           Row("Shapes", HStack(Center, 10, ColorPicker(second).ButtonBorderShape(Circle), ColorPicker(second).ButtonBorderShape(Capsule),
                                                ColorPicker(second).ButtonBorderShape(Components::ButtonBorderShape::RoundedRectangle(0.0)))),
                           Row("Styles", HStack(Center, 10, ColorPicker(colour, {.style = ColorWellStyle::Minimal}), ColorPicker(colour, {.style = ColorWellStyle::Expanded}),
                                                ColorPicker(faint, {.style = ColorWellStyle::Minimal}), ColorPicker(faint))),
                           Row("Own look", ColorPicker(own, [](Color now, bool) { return HStack(Center, 8, Shape(ShapeKind::Circle, now).Frame({.width = 18, .height = 18}), Text("Accent")); })),
                           Row("Disabled", ColorPicker(colour).Disabled())));
    }
};

// The textual date picker: date and time, date only, time only, and one disabled.
struct DatesPage {
    State<DateValue> when = DateValue{2026, 12, 20, 9, 41, 0};
    Element body() {
        return Page(VStack(Leading, 20, Row("Date and time", DatePicker(when)),
                           Row("Date", DatePicker(when, YearMonthDay)),
                           Row("Time", DatePicker(when, HourMinute)),
                           Row("Disabled", DatePicker(when).Disabled())));
    }
};

// The stepper and the bar: a stepper over a value with its label, the bar at that value, the sizes of both.
struct ProgressPage {
    State<double> count = 4.0, done = 0.35, stars = 3.0;
    Element body() {
        auto steppers = HStack(Center, 12, Stepper(count, 0, 10).ControlSize(Mini), Stepper(count, 0, 10).ControlSize(Small), Stepper(count, 0, 10),
                               Stepper(count, 0, 10).ControlSize(Large), Stepper(count, 0, 10).ControlSize(ExtraLarge), Stepper(count, 0, 10).Disabled());
        auto bars = VStack(Leading, 12, ProgressBar(*done).Frame({.width = 280}), ProgressBar(*done).ControlSize(Small).Frame({.width = 280}),
                           HStack(Center, 10, PushButton("Less", [*this] { done = std::max(0.0, *done - 0.25); }),
                                  PushButton("More", [*this] { done = std::min(1.0, *done + 0.25); })));
        auto busy = VStack(Leading, 12, ProgressBar().Frame({.width = 280}),
                           HStack(Center, 16, Spinner(), Spinner().ControlSize(Small), Spinner().ControlSize(Mini)));
        return Page(VStack(Leading, 20, Row(std::format("Count {}", *count), std::move(steppers)), Row(std::format("Done {:.0f}%", *done * 100.0), std::move(bars)),
                           Row("Busy", std::move(busy)),
                           Row("Disk", LevelIndicator(*done * 100.0, {.warning = 60, .critical = 85}).Frame({.width = 280})),
                           Row("Signal", LevelIndicator(*count, {.style = LevelIndicatorStyle::Discrete, .maximum = 10.0, .warning = 7, .critical = 9, .tiered = true}).Frame({.width = 280})),
                           Row("Rating", LevelIndicator(stars, {.style = LevelIndicatorStyle::Rating}))));
    }
};

// Symbols that turn into others: a slash, a badge, one with nothing in common, and strokes.
struct ChangingSymbols {
    State<bool> other = false;
    Element body() {
        const auto symbol = [&](std::string one, std::string two) { return SymbolImage(*other ? std::move(two) : std::move(one), 26.0).Frame({.width = 44}); };
        return HStack(Center, 12, ActionButton("", *other ? "speaker.slash.fill"_symbol : "speaker.fill"_symbol, [*this] { other = !*other; }).ButtonBorderShape(Circle).ButtonStyle(GlassStyle).ControlSize(ExtraLarge),
                      symbol("bell"_symbol, "bell.slash"_symbol), symbol("folder"_symbol, "folder.badge.plus"_symbol), symbol("folder.badge.gearshape"_symbol, "folder.badge.minus"_symbol),
                      symbol("play.fill"_symbol, "pause.fill"_symbol), symbol("heart"_symbol, "checkmark"_symbol))
            .ContentTransition(ContentTransition::SymbolReplace).FixedSize(true, false);
    }
};

struct GaugesPage {
    State<double> level = 0.6;
    State<std::string> place = std::string("Nothing chosen");
    Element body() {
        const std::string part = std::format("{:.0f}", *level * 100.0);
        const std::vector<Color> warm{{0.2f, 0.78f, 0.35f, 1.0f}, {1.0f, 0.8f, 0.0f, 1.0f}, {1.0f, 0.23f, 0.19f, 1.0f}};
        auto rings = HStack(Center, 24, Gauge(*level, {.style = GaugeStyle::AccessoryCircular, .currentValueLabel = part, .minimumValueLabel = "0", .maximumValueLabel = "100"}),
                            Gauge(*level, {.style = GaugeStyle::AccessoryCircular, .label = "km/h", .currentValueLabel = part, .gradient = warm}),
                            Gauge(*level, {.style = GaugeStyle::AccessoryCircularCapacity, .currentValueLabel = part}).Tint(Color{0.0f, 0.48f, 1.0f, 1.0f}),
                            Gauge(*level, {.style = GaugeStyle::AccessoryCircularCapacity, .currentValueLabel = part, .gradient = warm}));
        auto lines = VStack(Leading, 14, Gauge(*level, {.style = GaugeStyle::AccessoryLinear, .minimumValueLabel = "0", .maximumValueLabel = "100", .gradient = warm}),
                            Gauge(*level, {.style = GaugeStyle::AccessoryLinearCapacity, .label = "Battery", .currentValueLabel = part + "%"}),
                            Gauge(*level, {.label = "Disk", .currentValueLabel = part + " GB used", .minimumValueLabel = "0", .maximumValueLabel = "100"})).Frame({.width = 320});
        const std::vector<PathItem> places{{.title = "Macintosh HD", .symbol = "internaldrive"_symbol}, {.title = "Users", .symbol = "folder"_symbol}, {.title = "Shared documents", .symbol = "folder"_symbol},
                                           {.title = "Photographs of the summer", .symbol = "folder"_symbol}, {.title = "Italy", .symbol = "folder"_symbol}, {.title = "Venice.jpg", .symbol = "photo"_symbol}};
        auto path = PathControl(places, [*this, places](std::size_t i) { place = places[i].title; }).Frame({.width = 400});
        auto links = HStack(Center, 16, Link("Show the documentation", [] {}), HelpLink([] {}), HelpLink([] {}).ControlSize(Small), HelpLink([] {}).Disabled());
        auto badges = VStack(Leading, 8, Text("Inbox").Badge("12"), Text("Missed calls").Badge("3", true)).Frame({.width = 220});
        return Page(VStack(Leading, 20, Row("Level", Slider(level).Frame({.width = 320})), Row("Rings", std::move(rings)), Row("Lines", std::move(lines)), Row("Links", std::move(links)), Row("Badges", std::move(badges)), Row("Path", VStack(Leading, 8, std::move(path), Text(*place))), Row("Symbols", ChangingSymbols{})));
    }
};

// A glass that comes out of its neighbour and goes back into it, two that are one, and one that answers to the pointer.
struct JoinedGlass {
    State<bool> open = false;
    Namespace glasses;
    Element body() {
        std::vector<Element> row;
        row.push_back(ActionButton("", *open ? "xmark"_symbol : "ellipsis"_symbol, [*this] { WithAnimation(Animation::Default(), [&] { open = !*open; }); })
                          .ButtonBorderShape(Circle).ButtonStyle(GlassStyle).ControlSize(ExtraLarge).GlassEffectID("more", glasses).Id("more"));
        if (*open) row.push_back(ActionButton("", "paperclip"_symbol, [] {}).ButtonBorderShape(Circle).ButtonStyle(GlassStyle).ControlSize(ExtraLarge).GlassEffectID("clip", glasses).Id("clip"));
        return HStack(Center, 24, GlassEffectContainer(20, HStack({Center, 12.0}, std::move(row))),
                      GlassEffectContainer(20, HStack(Center, 24, Text("One").Padding(12.0).GlassEffect().GlassEffectUnion("pair", glasses),
                                                      Text("Glass").Padding(12.0).GlassEffect().GlassEffectUnion("pair", glasses))),
                      Text("Corners").Padding(12.0).GlassEffect(Glass::Regular().Interactive(), RoundedRectangle(12.0))).FixedSize(true, false);
    }
};

// Liquid Glass's controls together, as Apple's showcase of them sets them out: the glass buttons (icon only, in containers, tinted and
// prominent), a switch, the slider, the segmented control, a search field and a menu; the arrangement is Glassier's.
struct LiquidGlassPage {
    State<int> count = 0, mode = 0;
    State<bool> on = true, off = false;
    State<double> amount = 0.35, hue = 0.3;
    State<std::string> query = std::string();
    Element body() {
        auto press = [*this] { count += 1; };
        const auto rgb = [](int r, int g, int b) { return Color{r / 255.0f, g / 255.0f, b / 255.0f, 1.0f}; };
        // ControlGroup sections in the toolbar's style, as the Liquid Glass preview's toolbar: one platter of glass per section.
        auto icons = HStack(Center, 12, ActionButton("", "chevron.left"_symbol, press).ButtonBorderShape(Circle).ButtonStyle(GlassStyle),
                            Toolbar(ToolbarGroup(ActionButton("", "paperclip"_symbol, press), ActionButton("", "location.circle"_symbol, press)),
                                    ToolbarGroup(ActionButton("", "plus"_symbol, press), ActionButton("", "arrow.uturn.backward"_symbol, press)))
                                .ButtonStyle(GlassStyle),
                            ActionButton("", "checkmark"_symbol, press).ButtonStyle(GlassProminent))
                         .ImageScale(Large);
        auto actions = HStack(Center, 12, ActionButton("Delete", press).ButtonStyle(GlassStyle(Glass::Regular().Tint(rgb(222, 25, 68)))),
                              ActionButton("Play", "play.fill"_symbol, press).ButtonStyle(GlassProminent), ActionButton("Continue", press).ButtonStyle(GlassProminent),
                              ActionButton("Cancel", press).ButtonStyle(GlassStyle));
        auto toggles = HStack(Center, 16, Switch(on), Switch(off), HStack({}, Slider(amount)).Frame({.width = 220}));
        auto menu = MenuButton("Options", {Titled("Share"), Titled("Copy"), Titled("Copy Transcript"), Titled("Duplicate")});
        // DesignLibrary's ColorSlider over the showcase's colours: the knob of the colour under it, glass while it is held.
        const std::vector<ColorStop> stops = {{rgb(254, 31, 182), 0.0},  {rgb(255, 17, 105), 0.2},  {rgb(253, 41, 55), 0.32}, {rgb(255, 124, 54), 0.45},
                                              {rgb(255, 236, 64), 0.66}, {rgb(213, 254, 96), 0.84}, {rgb(59, 230, 115), 1.0}};
        auto colours = Element(ColorSliderView{stops, ColorSliderGradientAt(stops, *hue), *hue, false, 0.1, [*this](double value, bool) { hue = value; }})
                           .Frame({.width = 280});
        return Page(VStack(Leading, 22, std::move(icons).ControlSize(ExtraLarge), std::move(actions).ControlSize(ExtraLarge),
                           std::move(toggles).ControlSize(Large), std::move(colours), SegmentedControl({"Style", "Text", "Arrange"}, mode).ControlSize(Large),
                           HStack(Center, 12, EditedSearchField("Search", query).Frame({.width = 240}), std::move(menu).ControlSize(Large)),
                           JoinedGlass{}, Text(std::format("Pressed {} times", *count))));
    }
};

// The page's commands, whose keys the person changes below: the buttons and the menu have them from the same names.
struct ShortcutsPage {
    State<int> count = 0;
    State<bool> bold = false;
    State<std::string> note = std::string("Type here");
    Element body() {
        MenuItem less, bolder;
        less.title = "One Less", less.command = "count.less", less.action = [*this] { count -= 1; };
        bolder.title = "Bold", bolder.command = "text.bold", bolder.checked = *bold, bolder.action = [*this] { bold = !*bold; };
        auto buttons = HStack(Center, 12, PushButton("One More", [*this] { count += 1; }).KeyCommand("count.more"), MenuButton("Edit", {less, bolder}),
                              PushButton("Zero", [*this] { count = 0; }).KeyCommand("count.zero"));
        std::string told = std::format("Pressed {} times", *count);
        auto state = HStack(Center, 16, *bold ? Components::BoldText(told) : Text(told), TextField("Note", note).Frame({.width = 160}));
        return VStack(Leading, 0, VStack(Leading, 16, std::move(buttons), std::move(state)).Padding({24, 24, 0, 24}), ScrollContainer{{}, KeyBindingsForm()});
    }
};

} // namespace

std::vector<App::SidebarPane> ComponentsApp::Pages() {
    UseKeyCommands("Components", {{"count.more", "One More", "Count", {{Key::Plus}}},
                                  {"count.less", "One Less", "Count", {{Key::Minus}}},
                                  {"count.zero", "Zero", "Count", {{Key::Digit0}}},
                                  {"text.bold", "Bold", "Text", {{Key::B}}},
                                  {"text.find", "Find", "Text", {{Key::F, Command | Shift}}}});
    const auto colour = [](int r, int g, int b) { return Color{r / 255.0f, g / 255.0f, b / 255.0f, 1.0f}; };
    const auto page = [](std::string title, std::string symbol, Color light, Color dark, std::function<Runtime::Element()> detail) {
        App::SidebarPane made;
        made.title = std::move(title), made.symbol = std::move(symbol), made.enclosureLight = light, made.enclosureDark = dark, made.detail = std::move(detail);
        return made;
    };
    std::vector<App::SidebarPane> all;
    const auto section = [&all](const char* title, std::vector<App::SidebarPane> pages) {
        for (App::SidebarPane& page : pages) page.section = title, all.push_back(std::move(page));
    };
    section("Controls",
            {page("Buttons", "button.horizontal.top.press"_symbol, colour(0, 122, 255), colour(10, 132, 255), [] { return Runtime::Element(ButtonsPage{}); }),
             page("Switches and Sliders", "switch.2"_symbol, colour(52, 199, 89), colour(48, 209, 88), [] { return Runtime::Element(SwitchesPage{}); }),
             page("Choices and Menus", "list.bullet.rectangle"_symbol, colour(255, 149, 0), colour(255, 159, 10), [] { return Runtime::Element(ChoicesPage{}); }),
             page("Steppers and Progress", "plusminus"_symbol, colour(255, 59, 48), colour(255, 69, 58), [] { return Runtime::Element(ProgressPage{}); }),
             page("Gauges and Links", "gauge.with.dots.needle.67percent"_symbol, colour(255, 149, 0), colour(255, 159, 10), [] { return Runtime::Element(GaugesPage{}); }),
             page("Dates", "calendar"_symbol, colour(255, 59, 48), colour(255, 69, 58), [] { return Runtime::Element(DatesPage{}); }),
             page("Colour", "paintpalette"_symbol, colour(175, 82, 222), colour(191, 90, 242), [] { return Runtime::Element(ColourPage{}); })});
    section("Lists and Layout",
            {page("Lists", "list.bullet"_symbol, colour(255, 149, 0), colour(255, 159, 10), [] { return Runtime::Element(ListsPage{}); }),
             page("Tables", "tablecells"_symbol, colour(88, 86, 214), colour(94, 92, 230), [] { return Runtime::Element(TablesPage{}); }),
             page("Columns", "rectangle.split.3x1"_symbol, colour(52, 199, 89), colour(48, 209, 88), [] { return Runtime::Element(ColumnsPage{}); }),
             page("Grids", "square.grid.3x2"_symbol, colour(52, 199, 89), colour(48, 209, 88), [] { return Runtime::Element(GridsPage{}); }),
             page("Groups", "rectangle.split.2x1"_symbol, colour(175, 82, 222), colour(191, 90, 242), [] { return Runtime::Element(GroupsPage{}); }),
             page("Scrolling", "scroll"_symbol, colour(0, 122, 255), colour(10, 132, 255), [] { return Runtime::Element(ScrollingPage{}); })});
    section("Text",
            {page("Text", "character.cursor.ibeam"_symbol, colour(142, 142, 147), colour(152, 152, 157), [] { return Runtime::Element(TextPage{}); }),
             page("Fonts and Labels", "textformat"_symbol, colour(142, 142, 147), colour(152, 152, 157), [] { return Runtime::Element(FontsPage{}); })});
    section("Input",
            {page("Gestures", "hand.tap"_symbol, colour(255, 45, 85), colour(255, 55, 95), [] { return Runtime::Element(GesturesPage{}); }),
             page("Drag and Drop", "arrow.up.and.down.and.arrow.left.and.right"_symbol, colour(0, 122, 255), colour(10, 132, 255), [] { return Runtime::Element(DragPage{}); }),
             page("Shortcuts", "keyboard"_symbol, colour(142, 142, 147), colour(152, 152, 157), [] { return Runtime::Element(ShortcutsPage{}); })});
    section("Appearance",
            {page("Liquid Glass", "drop"_symbol, colour(0, 199, 190), colour(0, 210, 200), [] { return Runtime::Element(LiquidGlassPage{}); }),
             page("Effects", "wand.and.sparkles"_symbol, colour(255, 45, 85), colour(255, 55, 95), [] { return Runtime::Element(EffectsPage{}); })});
    section("iPhone",
            {page("Controls", "iphone"_symbol, colour(0, 122, 255), colour(10, 132, 255), [] { return Runtime::Element(PhonePage{}); }),
             page("Pages", "circle.grid.3x3"_symbol, colour(88, 86, 214), colour(94, 92, 230), [] { return Runtime::Element(PagesPage{}); }),
             page("Grouped Lists", "list.bullet"_symbol, colour(255, 45, 85), colour(255, 55, 95), [] { return Runtime::Element(PhoneListsPage{}); }),
             page("Navigation Bar", "inset.filled.topthird.rectangle"_symbol, colour(255, 149, 0), colour(255, 159, 10), [] { return Runtime::Element(NavigationPage{}); }),
             page("Sheets", "inset.filled.bottomhalf.rectangle"_symbol, colour(52, 199, 89), colour(48, 209, 88), [] { return Runtime::Element(SheetsPage{}); }),
             page("Tab Bar", "dock.rectangle"_symbol, colour(0, 199, 190), colour(0, 210, 200), [] { return Runtime::Element(TabBarPage{}); })});
    return all;
}
