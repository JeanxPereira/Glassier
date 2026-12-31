// StarterCheck --dump <png> [--gallery | --glass [--rounded] | --split | --languages]: Starter's view drawn with no window (GlassierApp/Dump.h: --do, --scale, --timing), or with --gallery one of
// what a view brings with no work of its program's: a Form's boxes, a menu, art of the system's catalogs, a scroll. --glass is a scroll of glass
// controls over stripes, between two bands it is cut at; --rounded gives it corners. --tiles is a grid of items; --split is a window of a sidebar and a detail (NavigationSplitView), --long with a long form in it, --extends with a picture that goes on under them, --scopes with bars under its toolbar, --tabs 3 with that many tabs, --customize bar|sheet with a toolbar the person chooses; --print <pdf> [--landscape] writes a document;
// --languages has a button for each language of its strings.
// --columns is a window of a sidebar, a list, a detail with a stack of pages, and an inspector; --stack one of a stack alone. With --window, programs.
// --keys has Tab stop at every control.
// --folders is a ColumnBrowser, several of whose rows may be chosen.
// --presents <popover | sheet | stack | alert | both | none> is a view with a button for each thing a view presents, open with that one; with --window, a program.
// --extra <menu | panel> is what a picture in the bar opens, under a bar at the top, or over one at the bottom with --low; with --window, a
// program of that picture alone.
// --split --window opens it as a program does, for a desktop of its own.
// --table is ten thousand files in a Table, sorted by its header, with a symbol in the first cell and what is chosen and opened below it; with
// --window, a program that tells the same on stderr.
// --windows is a program of three scenes over one count, each body told on stderr; the strip in the middle of each window adds
// to it, opens another window, the one there is one of, the settings, and closes the window, from left to right.
#include "StarterView.h"

#include <GlassierApp/App.h>
#include <GlassierApp/Application.h>
#include <GlassierApp/Dump.h>
#include <GlassierApp/ViewWindow.h>

#include <Glassier/Platform/Locale.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace Glassier;
using namespace Glassier::UI;

struct Gallery {
    State<bool> on = true;
    State<int> sort = 0;
    State<DateValue> when = DateValue{2026, 12, 25, 9, 41, 0};
    State<std::string> query = std::string(), name = std::string("Studio"), comment = std::string();
    Element body() {
        auto form = GroupedFormView({FormSection("General", {FormCellRow(TextField("Computer Name", name)), FormCellRow(TextField("Comment", comment, {.prompt = "Optional"})),
                                                             FormRow("Wi-Fi", Switch(on)), FormRow("Sort by", PopUpButton({"Name", "Size", "Kind"}, sort)),
                                                             FormRow("Date", DatePicker(when)), FormRow("Busy", Spinner().ControlSize(Small))}),
                                     FormSection("Files", {FormRow("Search", EditedSearchField("Search", query).Frame({.width = 160}))})});
        TableRow row;
        row.cells = {"Notes.txt", "4 KB"};
        return ScrollContainer{{}, VStack(Center, 0, std::move(form), Table({{"Name", 200}, {"Size", 80}}, {row, row, row}).Padding(20.0))};
    }
};

// Rows two fingers bring actions out of, short ones and one tall enough for the titles to be under the pictures.
struct Swiped {
    State<std::vector<int>> rows = std::vector<int>{0, 1, 2, 3, 4, 5};
    State<std::optional<std::string>> chosen = std::optional<std::string>("1");
    State<std::string> said = std::string("Nothing yet");
    Element body() {
        const auto row = [this](int i) {
            return UI::Text("Message " + std::to_string(i))
                .Frame({.height = i == 2 ? 56.0 : 20.0})
                .SwipeActions(HorizontalEdge::Trailing, {{.title = "Delete", .symbol = "trash"_symbol, .action = [rows = rows, i] { auto left = *rows; std::erase(left, i); rows.Set(left); }, .destructive = true},
                                                         {.title = "Flag", .symbol = "flag"_symbol, .action = [said = said, i] { said.Set("Flagged " + std::to_string(i)); }, .tint = Glassier::Color{1.0f, 0.55f, 0.0f, 1.0f}}})
                .SwipeActions(HorizontalEdge::Leading, {{.title = "Unread", .symbol = i % 2 == 0 ? "envelope.badge"_symbol : "", .action = [said = said, i] { said.Set("Unread " + std::to_string(i)); }}});
        };
        return VStack(Leading, 0.0, List({Runtime::ForEach(*rows, [](int i) { return std::to_string(i); }, row)}, Binding(chosen)), UI::Text(*said).Padding(10.0));
    }
};

// A picture's well with one and without, the rules around a page, and what may be done with it.
struct Desk {
    State<std::shared_ptr<const Image>> picture = Painted(), none = std::shared_ptr<const Image>();
    State<double> tab = 90.0;
    static std::shared_ptr<const Image> Painted() {
        Image image = Image::Make(160, 90);
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x) {
                float* const p = image.Pixel(x, y);
                p[0] = static_cast<float>(x) / 160.0f, p[1] = 0.5f, p[2] = static_cast<float>(y) / 90.0f, p[3] = 1.0f;
            }
        return std::make_shared<const Image>(std::move(image));
    }
    Element body() {
        return VStack(Leading, 12.0, HStack(Center, 12.0, ImageWell(picture).Frame({.width = 120, .height = 90}), ImageWell(none).Frame({.width = 90, .height = 90}), ImageWell(picture).Frame({.width = 90, .height = 90}).Disabled(true)),
                      ShareLink({.title = "Glassier", .text = "A window that looks at home", .address = "https://example.com"}),
                      Ruler({.markers = {{.at = *tab, .symbol = "arrowtriangle.down.fill"_symbol, .label = "Tab", .moved = [tab = tab](double at) { tab.Set(at); }}}}),
                      Ruler({.unit = RulerUnit::Centimeters, .origin = 20.0}), Ruler({.unit = RulerUnit::Points}),
                      HStack(Center, 30.0, Ruler({.vertical = true}), Ruler({.unit = RulerUnit::Points, .vertical = true}), Ruler({.unit = RulerUnit::Picas, .vertical = true, .zoom = 2.0})).Frame({.height = 200}))
            .Padding(20.0).Background(Components::Shape(Components::ShapeKind::Rectangle, Glassier::Window::WindowBackground(Env<Components::AppearanceKey>())));
    }
};

// Fonts that are not the system's, each beside the system's own.
struct Lettered {
    Element body() {
        const auto line = [](const std::string& name) {
            return HStack({Runtime::VerticalAlignment::FirstTextBaseline, 10.0}, UI::Text(name + " Ag 123").Font(Font::Custom(name, 20.0)), UI::Text("bold").Font(Font::Custom(name, 20.0).Bold()), UI::Text("italic").Font(Font::Custom(name, 20.0).Italic()),
                          UI::Text("system").Font(Font::System(20.0)));
        };
        const auto design = [](const std::string& name, UI::FontDesign design) {
            const Font font = Font::System(20.0, UI::FontWeight::Regular, design);
            return HStack({Runtime::VerticalAlignment::FirstTextBaseline, 10.0}, UI::Text(name + " Ag 123").Font(font), UI::Text("light").Font(font.Weight(UI::FontWeight::Light)), UI::Text("bold").Font(font.Bold()), UI::Text("black").Font(font.Weight(UI::FontWeight::Black)),
                          UI::Text("italic").Font(font.Italic()), UI::Text("bold italic").Font(font.Bold().Italic()), UI::Text("system").Font(Font::System(20.0)));
        };
        return VStack({Runtime::HorizontalAlignment::Leading, 8.0}, line("Georgia"), line("Consolas"), line("Bahnschrift"), line("Segoe UI Variable Text"), line("Arial Black"), line("No Such Font"),
                      VStack({Runtime::HorizontalAlignment::Leading, 8.0}, design("Serif", UI::FontDesign::Serif), design("Rounded", UI::FontDesign::Rounded),
                      design("Monospaced", UI::FontDesign::Monospaced), HStack(Center, 20.0, UI::Text("Gypsy jumping quietly, (quickly)").Font(Font::System(22.0)).Underline(), UI::Text("Gypsy jumping").Font(Font::System(22.0)).Underline().Strikethrough().FontDesign(UI::FontDesign::Serif), UI::Text("g y p").Underline())))
            .Padding(20.0);
    }
};

// A text and the bar that searches it.
struct Written {
    State<std::string> text = std::string("The quick brown fox jumps over the lazy dog.\nThen the fox sleeps, and the dog looks at the moon until the morning.\n\nNothing else happens there.");
    State<bool> finding = true;
    Element body() { return TextEditor(text).FindNavigator(finding); }
};

// A text of parts with looks of their own, shown and written.
struct Styled {
    static AttributedString Words() {
        AttributedString words("Rich text", {.font = Font::Title().Bold()});
        words += AttributedString(" keeps ");
        words += AttributedString("bold", {.font = Font::Body().Bold()});
        words += AttributedString(", ");
        words += AttributedString("italic", {.font = Font::Body().Italic()});
        words += AttributedString(", ");
        words += AttributedString("lines", {.underline = true});
        words += AttributedString(" and ");
        words += AttributedString("marks", {.backgroundColor = Color{1.0f, 0.85f, 0.2f, 0.6f}});
        words += AttributedString(", with ");
        words += AttributedString("a link", {.link = "https://example.com"});
        words += AttributedString(" and ");
        words += AttributedString("Georgia", {.font = Font::Custom("Georgia", 20.0), .foregroundColor = Color{0.8f, 0.2f, 0.3f, 1.0f}});
        words += AttributedString(" on one baseline.");
        return words;
    }
    State<AttributedString> text = Words();
    State<Components::AttributedTextSelection> selection = Components::AttributedTextSelection{};
    Element body() {
        return VStack({Runtime::HorizontalAlignment::Leading, 14.0}, UI::Text(Words()), UI::Text(Words()).LineLimit(1), UI::Text(Words()).LineLimit(2).MultilineTextAlignment(UI::TextAlignment::Center),
                      TextEditor(text, {.selection = selection}).Frame({.height = 110.0})).TextSelection().Padding(20.0);
    }
};

// The font panel, and the button that has it.
struct Picked {
    State<Font> font = Font::Custom("Georgia", 24.0);
    Element body() { return VStack({Runtime::HorizontalAlignment::Leading, 10.0}, UI::FontPicker(font), UI::FontPanel(font)).Padding(10.0); }
};

// The path and the tokens: their styles, a drop, a menu of each token.
struct Places {
    State<std::string> told = std::string("Nothing");
    State<std::vector<std::string>> tags = std::vector<std::string>{"Paris", "Lisbon", "Recife"};
    Element body() {
        const std::vector<PathItem> items = {{.title = "Disk", .symbol = "externaldrive"_symbol}, {.title = "Projects", .symbol = "folder"_symbol}, {.title = "Report.txt", .symbol = "document"_symbol}};
        const Components::PathControlOptions options{.chosen = [told = told, items](std::size_t i) { told = items[i].title; },
                                                     .accepts = [](std::size_t i, const Runtime::Transfer& what) { return i < 2 && what.text.has_value(); },
                                                     .dropped = [told = told, items](std::size_t i, const Runtime::Transfer& what) { return told = *what.text + " in " + items[i].title, true; }};
        Components::PathControlOptions popUp = options;
        popUp.style = Components::PathStyle::PopUp;
        return VStack({Runtime::HorizontalAlignment::Leading, 14.0}, UI::PathControl(items, options), UI::PathControl(items, options).Environment<Runtime::LayoutDirectionKey>(Runtime::LayoutDirection::RightToLeft),
                      UI::PathControl(items, popUp), UI::Text(*told),
                      TokenField("Tags", tags, {.tokenMenu = [told = told](const std::string& token) { return token == "Lisbon" ? std::vector<MenuItem>() : std::vector<MenuItem>{{.title = "Show " + token, .action = [told, token] { told = token; }}}; }}).Frame({.width = 320}),
                      UI::Text("Drag me").Draggable(std::string("Words")))
            .Padding(20.0);
    }
};

// Columns of folders, several of whose rows may be chosen.
struct Browsed {
    State<std::vector<std::string>> path = std::vector<std::string>{"Projects"};
    State<std::set<std::string>> chosen = std::set<std::string>{};
    Element body() {
        const auto files = [] { return std::vector<BrowserItem>{{"A name that is longer than the column", "A name that is longer than the column", "document"_symbol}, {"Notes", "Notes", "document"_symbol}, {"Report", "Report", "document"_symbol}}; };
        const std::vector<BrowserItem> disk = {{"Music", "Music", "folder"_symbol, files}, {"Projects", "Projects", "folder"_symbol, files}};
        return ColumnBrowser(disk, path, {.title = "Disk", .columnWidth = 160, .selection = chosen}).Frame({.width = 560, .height = 200}).Padding(20.0);
    }
};

// Buttons that go together, at each size.
struct Controls {
    State<bool> bold = true, italic = false;
    State<std::vector<std::string>> tags = std::vector<std::string>{"Paris"};
    State<int> done = 0;
    Element body() {
        const std::vector<MenuItem> menu = {{.title = "Send Later", .action = [done = done] { done = 10; }}, {.title = "Send Tonight", .action = [done = done] { done = 20; }}};
        const auto row = [&](Components::ControlSize size) {
            return HStack(Center, 12.0, ControlGroup({{.symbol = "bold"_symbol, .on = bold}, {.symbol = "italic"_symbol, .on = italic}, {.symbol = "textformat"_symbol, .menu = menu}}),
                          ComboButton("Send", "paperplane"_symbol, [done = done] { done = *done + 1; }, menu), ComboButton("Send", [done = done] { done = *done + 1; }, menu, ComboButtonStyle::Unified))
                .ControlSize(size);
        };
        return VStack(Leading, 14.0, row(Mini), row(Small), row(Regular), row(Large), row(ExtraLarge),
                      HStack(Center, 12.0, ControlGroup({{.title = "Back", .action = [done = done] { done = -1; }, .menu = menu}, {.title = "Next", .action = [] {}, .enabled = false}, {.title = "Close", .action = [] {}}}),
                             PushButton("Button"), UI::Text(std::to_string(*done))),
                      ComboButton("Off", [] {}, menu).Disabled(true),
                      TokenField("Tags", tags, {.completions = [](const std::string& typed) {
                          std::vector<std::string> found;
                          for (const char* const city : {"Lisbon", "Lima", "London", "Los Angeles"})
                              if (std::string_view(city).starts_with(typed)) found.push_back(city);
                          return found;
                      }}).Frame({.width = 320}))
            .Padding(20.0).Background(Components::Shape(Components::ShapeKind::Rectangle, Glassier::Window::WindowBackground(Env<Components::AppearanceKey>())));
    }
};

// A timer's panel, as a picture in the bar opens it.
struct Timer {
    State<double> length = 0.4;
    State<bool> sound = true;
    State<int> after = 0;
    Element body() {
        return VStack(Leading, 12.0, UI::Text("Timer").Font(Font::Headline()), Slider(length),
                      HStack(Center, 8.0, UI::Text("Sound"), Spacer(), Switch(sound)), HStack(Center, 8.0, UI::Text("Then"), Spacer(), PopUpButton({"Nothing", "Sleep", "Lock"}, after)),
                      HStack(Center, 8.0, Spacer(), PushButton("Close", Env<DismissKey>()), PushButton("Quit", [] { App::Terminate(); })))
            .Padding(16.0);
    }
};

App::MenuBarExtra Extra(bool panel) {
    App::MenuBarExtra extra;
    extra.title = "Timer", extra.symbol = "timer"_symbol;
    if (panel) extra.content = [] { return Timer{}; };
    else extra.menu = [](Components::OpenWindowAction) {
        std::vector<MenuItem> items(4);
        items[0].title = "Start", items[0].symbol = "play.fill"_symbol;
        items[1].title = "Length", items[1].submenu = {{.title = "15 minutes"}, {.title = "25 minutes", .checked = true}};
        items[2] = MenuItem::Separator();
        items[3].title = "Quit", items[3].action = [] { App::Terminate(); };
        return items;
    };
    return extra;
}

struct FileTable {
    struct File {
        std::string name, kind;
        int size = 0;
    };
    using Rows = std::shared_ptr<const std::vector<TableRow>>;
    State<std::vector<TableSort>> sort = std::vector<TableSort>{{"name"}};
    State<std::set<std::string>> chosen = std::set<std::string>{"file3"};
    State<std::string> opened = std::string("Nothing opened");
    State<UI::TableCustomization> columns = UI::TableCustomization{};
    State<Rows> rows = Sorted({{"name"}});
    bool tells = false;
    Element body() {
        const Binding<std::vector<TableSort>> sorting([sort = sort] { return sort.Get(); }, [sort = sort, rows = rows](std::vector<TableSort> by) { rows = Sorted(by), sort = std::move(by); });
        const auto name = [rows = *rows](const TableCell& cell) -> std::optional<Element> {
            if (cell.column != 0) return std::nullopt;
            const Color tint = cell.emphasized ? cell.text : Components::AccentColor(Env<Components::AppearanceKey>());
            const auto at = std::ranges::find(*rows, cell.row, &TableRow::id);
            return HStack(Center, 5, Components::SymbolImage("doc.fill", 13.0, Symbol::MediumRegularScalars, tint), Components::TextLine(at == rows->end() ? "" : at->cells[0], 13.0, cell.text));
        };
        if (tells) std::fprintf(stderr, "%zu from %s, by %s %s, %s\n", chosen->size(), chosen->empty() ? "none" : chosen->begin()->c_str(), sort->front().key.c_str(), sort->front().ascending ? "up" : "down", opened->c_str());
        TableOptions options{.selection = chosen, .activate = [opened = opened](const std::string& id) { opened = "Opened " + id; }, .sort = sorting, .cell = name, .customization = columns};
        return VStack(Leading, 8, Table({{"Name", 160, "name", 60}, {"Size", 70, "size"}, {"Kind", 90}}, *rows, std::move(options)),
                      UI::Text(std::to_string(chosen->size()) + " selected. " + *opened).Padding(10.0));
    }

    static Rows Sorted(const std::vector<TableSort>& by) {
        std::vector<File> files;
        for (int i = 0; i < 10000; ++i) files.push_back({"File " + std::to_string(i), i % 3 == 0 ? "PDF document" : "Plain text", i * 7919 % 9973});
        const bool size = !by.empty() && by.front().key == "size", up = by.empty() || by.front().ascending;
        std::ranges::stable_sort(files, [&](const File& a, const File& b) { return size ? (up ? a.size < b.size : b.size < a.size) : (up ? a.name < b.name : b.name < a.name); });
        std::vector<TableRow> rows;
        for (File& file : files) rows.push_back({.cells = {file.name, std::to_string(file.size) + " KB", std::move(file.kind)}, .id = "file" + file.name.substr(5)});
        return std::make_shared<const std::vector<TableRow>>(std::move(rows));
    }
};

struct GlassScroll {
    double corner = 0.0;
    State<bool> on = true;
    State<int> tab = 0;
    State<double> amount = 0.4;
    State<std::string> query = std::string();
    Element body() {
        using Components::Shape, Components::ShapeKind;
        std::vector<Element> stripes;
        for (int i = 0; i < 24; ++i) stripes.push_back(Shape(ShapeKind::Rectangle, i % 2 != 0 ? Color{0.95f, 0.45f, 0.2f, 1.0f} : Color{0.1f, 0.35f, 0.8f, 1.0f}));
        const auto row = [&] {
            return VStack(Center, 14, HStack(Center, 12, ActionButton("Glass", [] {}).ButtonStyle(GlassStyle), ActionButton("Prominent", [] {}).ButtonStyle(GlassProminent)),
                          EditedSearchField("Search", query).Frame({.width = 200}), HStack({}, Slider(amount)).Frame({.width = 200}), Switch(on),
                          SegmentedControl({"One", "Two", "Three"}, tab, Components::SegmentedControlMorphology::Navigation),
                          UI::Text("On glass").Padding(12.0).Background(Components::GlassBackground()));
        };
        return ZStack({}, {VStack(Runtime::VStackOptions{Center, 0.0}, std::move(stripes)),
                      Element(ScrollContainer{{}, HStack(Center, 0, Spacer(), VStack(Center, 14, row(), row()).Padding(14.0), Spacer())}).Clipped(corner).Padding(40.0)});
    }
};

// Starter's view, and its languages to change to while it is open.
struct Languages {
    Element body() {
        std::vector<Element> buttons;
        for (const std::string_view language : Starter::Strings::kLanguages)
            buttons.push_back(PushButton(Platform::LanguageName(language), [language] { Platform::SetProcessLanguages({std::string(language)}); }));
        return VStack(Center, 24, StarterView{}, HStack(Runtime::HStackOptions{Center, 12.0}, std::move(buttons)));
    }
};

struct Mail {
    // More of them than a narrow window has room for, in the lengthy one.
    static std::vector<UI::WindowToolbarItem> Actions(bool lengthy) {
        const auto say = [](const char* what) { return [what] { std::fprintf(stderr, "%s\n", what); }; };
        std::vector<UI::WindowToolbarItem> items{ToolbarSymbolItem("square.and.pencil", say("write"), false, "New Message"), ToolbarSymbolItem("trash", say("delete"), false, "Delete")};
        if (!lengthy) return items;
        UI::MenuItem low{.title = "Low", .action = say("low")}, high{.title = "High", .action = say("high")};
        items.push_back(UI::ToolbarMenuItem("flag", {std::move(low), std::move(high)}, false, "Flag"));
        for (const auto& [symbol, label] : {std::pair("archivebox", "Archive"), std::pair("folder", "Move"), std::pair("printer", "Print"), std::pair("square.and.arrow.up", "Share")})
            items.push_back(ToolbarSymbolItem(symbol, say(label), false, label));
        return items;
    }
    // A picture at the top of what scrolls, that goes on under the sidebar and the toolbar.
    static Element Landscape(bool lengthy) {
        auto image = std::make_shared<Glassier::Image>(Glassier::Image::Make(480, 220));
        for (int y = 0; y < image->height; ++y)
            for (int x = 0; x < image->width; ++x) {
                float* const c = image->rgba.data() + (static_cast<std::size_t>(y) * 480 + x) * 4;
                const double sun = std::hypot(x - 60.0, y - 60.0), hill = 140.0 + 30.0 * std::sin(x * 0.03) + 10.0 * std::sin(x * 0.11);
                const float t = static_cast<float>(y) / 220.0f;
                c[0] = 0.25f + 0.6f * t, c[1] = 0.45f + 0.2f * t, c[2] = 0.85f - 0.3f * t, c[3] = 1.0f;
                if (sun < 28.0) c[0] = 1.0f, c[1] = 0.9f, c[2] = 0.5f;
                if (y > hill) c[0] = 0.1f, c[1] = (x / 24) % 2 != 0 ? 0.35f : 0.45f, c[2] = 0.2f;
            }
        // Shorter than the toolbar, its reflection is stretched.
        if (lengthy) return VStack(Leading, 0, Components::Picture(std::shared_ptr<const Glassier::Image>(image)).Frame({.height = 34}).BackgroundExtensionEffect(), Spacer());
        std::vector<Element> lines;
        for (int i = 0; i < 20; ++i) lines.push_back(UI::Text("Line " + std::to_string(i)));
        return ScrollContainer{{}, VStack(Leading, 12, Components::Picture(std::shared_ptr<const Glassier::Image>(image)).Frame({.height = 220}).BackgroundExtensionEffect(),
                                          VStack(Runtime::VStackOptions{Leading, 8.0}, std::move(lines)).Padding(16.0))};
    }
    bool lengthy = false, extends = false, scoped = false;
    State<int> scope = 0;
    State<bool> starred = true;
    int tabbed = 0;
    // A toolbar the person chooses, with its sheet open or not.
    bool custom = false;
    State<bool> customizing = false;
    State<std::vector<std::string>> chosen = std::vector<std::string>{"New Message", "Delete", "Flag"};
    State<std::vector<UI::WindowTab>> tabs = std::vector<UI::WindowTab>{};
    State<std::string> tab = std::string("1");
    State<std::string> box = std::string("inbox"), query = std::string(), name = std::string("Studio");
    State<bool> on = true, shown = true;
    State<int> sort = 0;
    Element body() {
        std::vector<SidebarSection> sections{{{}, {{"inbox", "Inbox", "tray"}, {"sent", "Sent", "paperplane"}, {"drafts", "Drafts", "doc"}}}, {"Folders", {}}};
        for (int i = 1; i <= (lengthy ? 20 : 3); ++i) sections[1].items.push_back({"folder" + std::to_string(i), "Folder " + std::to_string(i), "folder"});
        Element form = HStack({}, std::vector<Element>{});
        if (extends) {
            form = Landscape(lengthy);
        } else if (lengthy) {
            std::vector<Components::FormRowSpec> rows{FormRow("Wi-Fi", Switch(on)), FormRow("Sort by", PopUpButton({"Name", "Size", "Kind"}, sort)), FormCellRow(TextField("Name", name))};
            for (int i = 0; i < 16; ++i) rows.push_back(FormRow("Row " + std::to_string(i), Switch(on)));
            form = ScrollContainer{{}, GroupedFormView({FormSection("General", std::move(rows))})};
        } else {
            form = VStack(Center, 12, UI::Text("Showing " + *box), Switch(on), PushButton("Hide Sidebar", [shown = shown] { shown = false; }));
        }
        if (scoped)
            form = std::move(form)
                       .TitlebarAccessory(HStack(Center, 8, PushButton("Reply", "arrowshape.turn.up.left", [] {}), ToggleButton("Starred", "star", starred), ToggleButton("", "flag", on),
                                                 PushButton("Off", "trash", [] {}).Disabled(true), Spacer()).Padding(8.0), *on)
                       .SearchScopes({"All Mailboxes", "Inbox", "Sent"}, scope);
        if (tabbed > 0) {
            std::vector<UI::WindowTab> open = *tabs;
            if (open.empty())
                for (int i = 1; i <= tabbed; ++i) open.push_back({std::to_string(i), i == 2 ? "A Document of a Long Name That Does Not Fit" : "Document " + std::to_string(i)});
            const auto place = [open](const std::string& id) { return std::ranges::find(open, id, &UI::WindowTab::id) - open.begin(); };
            const auto close = [open, place, tabs = tabs](const std::string& id) mutable {
                auto left = open;
                left.erase(left.begin() + place(id));
                tabs = left;
            };
            form = std::move(form).WindowTabs(open, tab, {.close = close,
                                                          .add = [open, tabs = tabs]() mutable {
                                                              auto more = open;
                                                              more.push_back({std::to_string(open.size() + 1), "Untitled"});
                                                              tabs = more;
                                                          },
                                                          .move = [open, place, tabs = tabs](const std::string& id, std::size_t to) mutable {
                                                              auto other = open;
                                                              const UI::WindowTab moved = other[static_cast<std::size_t>(place(id))];
                                                              other.erase(other.begin() + place(id));
                                                              other.insert(other.begin() + static_cast<std::ptrdiff_t>(to), moved);
                                                              tabs = other;
                                                          },
                                                          .detach = close});
        }
        if (custom) {
            auto items = Actions(true);
            std::vector<UI::WindowToolbarItem> allowed;
            for (auto& item : items) {
                const std::string id = item.menu->title;
                allowed.push_back(std::move(item).Id(id));
            }
            allowed.push_back(UI::ToolbarFlexibleSpace().Id("space"));
            form = std::move(form).WindowToolbar(UI::ToolbarCustomization{std::move(allowed), {"New Message", "Delete", "Flag"}, chosen, customizing});
        }
        std::vector<UI::SearchSuggestion> found;
        for (const char* word : {"Invoices", "Invitations", "From Ana", "This Week", "With Attachments"})
            if (query->empty() || std::string(word).find(*query) != std::string::npos) found.push_back({.completion = word, .symbol = found.empty() ? "magnifyingglass" : ""});
        return NavigationSplitView{.sidebar = SidebarList(std::move(sections), box, {.search = query}).SearchSuggestions(std::move(found)), .detail = std::move(form), .title = *box,
                                   .navigation = {ToolbarSymbolItem("chevron.backward"), ToolbarSymbolItem("chevron.forward", [] {})},
                                   .actions = custom ? std::vector<UI::WindowToolbarItem>{} : Actions(lengthy),
                                   .sidebarWidth = {.minimum = 160, .ideal = 200, .maximum = 300}, .sidebarShown = shown};
    }
};

// Tiles that are selected, by a rectangle too, and dragged about.
struct Tiles {
    State<std::vector<std::string>> ids = [] {
        std::vector<std::string> all;
        for (int i = 1; i <= 40; ++i) all.push_back("Tile " + std::to_string(i));
        return all;
    }();
    State<std::set<std::string>> chosen = std::set<std::string>{"Tile 2"};
    Element body() {
        return UI::CollectionGrid(*ids, [](const std::string& id, const UI::CollectionItemState& state) {
            const float hue = static_cast<float>(std::stoi(id.substr(5)) % 7) / 7.0f;
            return VStack(Center, 4, Components::Shape(Components::ShapeKind::RoundedRectangle, Glassier::Color{0.3f + 0.6f * hue, 0.5f, 0.9f - 0.5f * hue, 1.0f}, 10.0).Frame({.width = 64, .height = 52}).Padding(5.0)
                                          .Background(Components::Shape(Components::ShapeKind::RoundedRectangle, Glassier::Color{0.5f, 0.5f, 0.5f, state.Chosen() ? 0.3f : 0.0f}, 12.0)),
                          UI::Text(id));
        }, {.itemSize = {86, 86}, .selection = chosen, .activate = [](const std::string& id) { std::fprintf(stderr, "open %s\n", id.c_str()); },
            .move = [ids = ids](const std::vector<std::size_t>& from, std::size_t to) mutable {
                std::vector<std::string> next = *ids;
                Runtime::Move(next, from, to);
                Runtime::WithAnimation(Runtime::Animation::Default(), [&] { ids = next; });
            }});
    }
};

// The same in groups, each under its title, and dragged from one to another.
struct GroupedTiles {
    State<std::vector<std::vector<std::string>>> groups = [] {
        std::vector<std::vector<std::string>> all(3);
        for (int i = 1; i <= 24; ++i) all[i <= 7 ? 0 : i <= 9 ? 1 : 2].push_back("Tile " + std::to_string(i));
        return all;
    }();
    State<std::set<std::string>> chosen = std::set<std::string>{"Tile 2"};
    Element body() {
        std::vector<UI::CollectionSection> sections;
        for (std::size_t i = 0; i < groups->size(); ++i)
            sections.push_back({(*groups)[i], UI::Text("Group " + std::to_string(i + 1)).Bold().Padding({0, 12, 0, 12}).Frame({.maxWidth = std::numeric_limits<double>::infinity(), .maxHeight = std::numeric_limits<double>::infinity(), .alignment = Runtime::Alignment::Leading()}).Background(UI::FillMaterial::Bar), {}, 28.0});
        return UI::CollectionGrid(std::move(sections), [](const std::string& id, const UI::CollectionItemState& state) {
            const float hue = static_cast<float>(std::stoi(id.substr(5)) % 7) / 7.0f;
            return VStack(Center, 4, Components::Shape(Components::ShapeKind::RoundedRectangle, Glassier::Color{0.3f + 0.6f * hue, 0.5f, 0.9f - 0.5f * hue, 1.0f}, 10.0).Frame({.width = 64, .height = 52}).Padding(5.0)
                                          .Background(Components::Shape(Components::ShapeKind::RoundedRectangle, Glassier::Color{0.5f, 0.5f, 0.5f, state.Chosen() ? 0.3f : 0.0f}, 12.0)),
                          UI::Text(id));
        }, {.itemSize = {86, 86}, .pinsHeaders = true, .selection = chosen,
            .regroup = [groups = groups](const std::vector<std::string>& ids, std::size_t section, std::size_t to) mutable {
                std::vector<std::vector<std::string>> next = *groups;
                const auto dragged = [&](const std::string& id) { return std::ranges::contains(ids, id); };
                to -= static_cast<std::size_t>(std::ranges::count_if(next[section].begin(), next[section].begin() + static_cast<std::ptrdiff_t>(to), dragged));
                for (std::vector<std::string>& group : next) std::erase_if(group, dragged);
                next[section].insert(next[section].begin() + static_cast<std::ptrdiff_t>(to), ids.begin(), ids.end());
                Runtime::WithAnimation(Runtime::Animation::Default(), [&] { groups = next; });
            }});
    }
};

// Pages one over the other: a folder in a folder.
struct Folder {
    int depth = 0;
    Element body() {
        std::vector<Element> lines;
        for (int i = 0; i < 24; ++i) lines.push_back(UI::Text("Line " + std::to_string(i) + " of page " + std::to_string(depth), 13.0, Components::HierarchicalLevel::Secondary));
        const auto navigation = Env<UI::NavigationKey>();
        auto page = VStack(Center, 10, NavigationLink("Open Folder " + std::to_string(depth + 1), depth + 1),
                           PushButton("Slide to Folder " + std::to_string(depth + 1), [navigation, next = depth + 1] {
                               NavigationPath path;
                               path.Append(next);
                               if (navigation) Runtime::WithAnimation(Runtime::Animation::Default(), [&] { navigation->push(path.Steps().back()); });
                           }),
                           GroupBox("Contents", {VStack(Runtime::VStackOptions{Leading, 6.0}, std::move(lines)).Padding(8.0)}))
                        .Padding(20.0);
        return Element(ScrollContainer{{}, HStack(Center, 0, Spacer(), std::move(page), Spacer())}).NavigationTitle(depth == 0 ? "Folders" : "Folder " + std::to_string(depth));
    }
};
// Links as the rows of a form.
struct FormLinks {
    Element body() {
        auto page = ScrollContainer{{}, GroupedFormView({FormSection("Network", {FormCellRow(NavigationLink("Wi-Fi", 1)), FormCellRow(NavigationLink("Bluetooth", 2)), FormCellRow(Element(NavigationLink("Ethernet", 3)).Disabled(true))}),
                                                         FormSection("Other", {FormCellRow(NavigationLink("Sharing", 4))})})};
        return UI::NavigationStack{.root = page, .destinations = {Components::Destination<int>([](int depth) { return Folder{depth}; })}};
    }
};
struct Folders {
    Element body() {
        return Element(UI::NavigationStack{.root = Folder{}, .destinations = {Components::Destination<int>([](int depth) { return Folder{depth}; })}})
            .WindowToolbar({ToolbarSymbolItem("plus", [] {}, false)});
    }
};

struct Columns {
    State<std::string> box = std::string("inbox");
    State<std::optional<std::string>> message = std::optional<std::string>("2");
    State<bool> inspecting = true;
    Element body() {
        std::vector<SidebarSection> sections{{{}, {{"inbox", "Inbox", "tray"}, {"sent", "Sent", "paperplane"}, {"drafts", "Drafts", "doc"}}}};
        std::vector<int> numbers(30);
        for (int i = 0; i < 30; ++i) numbers[static_cast<std::size_t>(i)] = i;
        auto list = List({Runtime::ForEach(numbers, [](int i) { return std::to_string(i); }, [](int i) { return UI::Text("Message " + std::to_string(i)); })}, Binding(message));
        auto inspector = ScrollContainer{{}, GroupedFormView({FormSection("Message", {FormRow("Kind", UI::Text("Mail")), FormRow("Size", UI::Text("4 KB"))})})};
        return NavigationSplitView{.sidebar = SidebarList(std::move(sections), box),
                                   .content = Element(std::move(list)).NavigationTitle("Inbox").WindowToolbar({ToolbarSymbolItem("line.3.horizontal.decrease", [] {}, false)}),
                                   .detail = UI::NavigationStack{.root = Folder{}, .destinations = {Components::Destination<int>([](int depth) { return Folder{depth}; })}},
                                   .inspector = Element(std::move(inspector)).WindowToolbar({ToolbarSymbolItem("info.circle", [inspecting = inspecting] { inspecting = false; }, false)}),
                                   .actions = {ToolbarSymbolItem("sidebar.trailing", [inspecting = inspecting] { inspecting = !*inspecting; })},
                                   .sidebarWidth = {.minimum = 150, .ideal = 180, .maximum = 300}, .contentWidth = {.minimum = 200, .ideal = 230, .maximum = 400},
                                   .inspectorShown = inspecting};
    }
};

// What a view presents over its window: --presents <popover | sheet | stack | alert | both | none> opens with it, and the buttons open each.
struct Presents {
    bool both = false, stacked = false, footed = false;
    State<bool> popover = false, sheet = false, alert = false, on = true;
    State<std::string> name = std::string("Studio");
    State<int> sort = 0;
    Element body() {
        const auto say = [](const char* what) { return [what] { std::fprintf(stderr, "%s\n", what); }; };
        std::fprintf(stderr, "presents: popover %d sheet %d alert %d name %s sort %d on %d\n", *popover, *sheet, *alert, name->c_str(), *sort, *on);
        Element card = VStack(Leading, 12, Components::BoldText("Sort the files"), TextField("Name", name).Frame({.width = 180}), PopUpButton({"Name", "Size", "Kind"}, sort),
                              HStack(Center, 8, Switch(on), UI::Text("Folders first").Help("Folders come before the files").Draggable([] {
                                  Runtime::Transfer words(std::string("Folders"));
                                  words.ended = [](bool released) { std::fprintf(stderr, "drag ended, %s\n", released ? "released" : "given up"); };
                                  return words;
                              })), Element(Reset{name})).Padding(16.0);
        return VStack(Center, 14, UI::Text("Sorted by " + std::to_string(*sort) + ", " + *name + (*on ? ", folders first" : "")),
                      PushButton("Popover", [popover = popover] { popover = !*popover; }).Popover(popover, std::move(card), Edge::Bottom),
                      PushButton("Sheet", [sheet = sheet] { sheet = true; }).Sheet(sheet, footed ? Element(Footed{name}) : stacked ? Element(Folders{}).Frame({.width = 320, .height = 280}) : Element(Page{.name = name, .asks = both}), say("sheet dismissed")),
                      PushButton("Alert", [alert = alert] { alert = true; })
                          .Alert("Delete \u201cNotes\u201d?", alert, {{"Delete", say("deleted"), AlertButtonRole::Destructive}, {"Keep", say("kept"), AlertButtonRole::Cancel}}, "This cannot be undone."));
    }

    // An alert a popover's own view asks for, by a state of its own.
    struct Reset {
        Binding<std::string> name;
        State<bool> sure = false;
        Element body() {
            return PushButton("Reset", [sure = sure] { sure = true; }).Alert("Reset the name?", sure, {{"Reset", [name = name] { name.Set("Studio"); }}, {"Cancel"}});
        }
    };

    // A sheet with its buttons at its foot.
    struct Footed {
        Binding<std::string> name;
        Element body() {
            const Components::DismissAction dismiss = Env<DismissKey>();
            const auto says = [dismiss](const char* what) { return [dismiss, what] { std::fprintf(stderr, "%s\n", what), dismiss(); }; };
            return VStack(Leading, 16, Components::BoldText("New Folder"), TextField("Name", name).Frame({.width = 260})).Frame({.width = 380}).Padding(20.0)
                .SheetToolbar({.confirmation = PushButton("Create", says("created")), .cancellation = PushButton("Cancel", says("cancelled")), .items = {PushButton("Learn More", [] {})}});
        }
    };

    struct Page {
        Binding<std::string> name;
        bool asks = false;
        State<bool> sure = asks;
        Element body() {
            const Components::DismissAction dismiss = Env<DismissKey>();
            return VStack(Leading, 16, Components::BoldText("New Folder"), TextField("Name", name).Frame({.width = 260}),
                          HStack(Center, 8, Spacer(), PushButton("Cancel", [sure = sure] { sure = true; }).Alert("Discard it?", sure, {{"Discard", [dismiss] { dismiss(); }}, {"Cancel"}}),
                                 PushButton("Create", [dismiss] { dismiss(); })))
                .Frame({.width = 280})
                .Padding(20.0);
        }
    };
};

// A window of --windows: the program's count under a strip of five parts to press.
struct Counting {
    std::string scene;
    Shared<int> count;
    Element body() {
        const int now = *count;
        std::fprintf(stderr, "%s shows %d\n", scene.c_str(), now);
        Runtime::LeafOptions strip;
        strip.kind = "Strip";
        strip.sizing = [](const Runtime::ProposedSize&) { return Size{200, 40}; };
        strip.input = std::make_shared<Strip>(count, Env<OpenWindowKey>(), Env<DismissKey>());
        return ZStack({}, {UI::Text(scene + " " + std::to_string(now)), Runtime::Leaf(std::move(strip))});
    }

    struct Strip final : Runtime::InputHandler {
        Strip(Shared<int> count, Components::OpenWindowAction open, Components::DismissAction dismiss) : count(std::move(count)), open(std::move(open)), dismiss(std::move(dismiss)) {}
        void OnPointer(Runtime::PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers) override {
            if (phase != Runtime::PointerPhase::Down) return;
            switch (static_cast<int>(point.x / 40.0)) {
            case 0: count.Update([](int& now) { ++now; }); break;
            case 1: open("notes"); break;
            case 2: open("about"); break;
            case 3: open(App::SettingsScene); break;
            default: dismiss(); break;
            }
        }
        Shared<int> count;
        Components::OpenWindowAction open;
        Components::DismissAction dismiss;
    };
};

// Two pages of a document in a PDF, with no dialog.
int PrintTo(const std::string& pdf, const App::Arguments& arguments) {
    std::string error;
    const std::filesystem::path resources = App::FindAssets();
    const std::unique_ptr<Platform::Printer> printer = Platform::Printer::ToFile(pdf, arguments.Has("--landscape"), &error);
    const UI::PrintDocument document{.title = "Relatório nº 1", .pages = [](Size page) {
        std::vector<Element> lines;
        for (int i = 1; i <= 20; ++i) lines.push_back(UI::Text("Line " + std::to_string(i) + " of a page of " + std::to_string(std::lround(page.width)) + " by " + std::to_string(std::lround(page.height)) + " points."));
        return std::vector<Element>{VStack(Runtime::VStackOptions{Leading, 8.0}, std::move(lines)).Padding(36.0), Element(StarterView{})};
    }};
    if (printer && Components::Print(*printer, document, Components::ControlArt::Of(resources), &error)) return 0;
    return App::ReportFailure("StarterCheck", error), 1;
}

int RunWindows(int argc, char** argv) {
    const Shared<int> count(0);
    const auto view = [count](const char* scene) { return [count, scene] { return Element(Counting{scene, count}); }; };
    return App::RunApp(argc, argv, {.program = "Windows"}, {{.id = "notes", .window = {.body = {360, 240}, .title = "Notes"}, .content = view("notes"), .many = true},
                                                            {.id = "about", .window = {.body = {280, 200}, .title = "About", .resizable = false}, .content = view("about")},
                                                            {.id = App::SettingsScene, .window = {.body = {300, 220}, .title = "Settings"}, .content = view("settings")}});
}

} // namespace

int main(int argc, char** argv) try {
    const App::Arguments arguments(argc, argv);
    if (arguments.Has("--split") && arguments.Has("--window")) return App::RunView(argc, argv, {.body = {720, 440}, .program = "Split"}, Mail{.lengthy = arguments.Has("--long")});
    if (const std::optional<std::string> pdf = arguments.Value("--print")) return PrintTo(*pdf, arguments);
    const bool columns = arguments.Has("--columns"), stack = arguments.Has("--stack");
    const Size wide = columns ? Size{1100, 560} : Size{480, 400};
    if ((columns || stack) && arguments.Has("--window")) return App::RunView(argc, argv, {.body = wide, .program = "Columns"}, columns ? Element(Columns{}) : Element(Folders{}));
    if (arguments.Has("--windows")) return RunWindows(argc, argv);
    if (arguments.Has("--table") && arguments.Has("--window")) return App::RunView(argc, argv, {.body = {420, 360}, .program = "Presents"}, FileTable{.tells = true});
    const std::optional<std::string> extra = arguments.Value("--extra");
    if (extra && arguments.Has("--window")) return App::RunApp(argc, argv, {.program = "Timer", .extras = {Extra(*extra == "panel")}}, {});
    const std::string presents = arguments.Value("--presents").value_or("");
    const auto presenting = [&] { return Presents{.both = presents == "both", .stacked = presents == "stack", .footed = presents == "footed", .popover = presents == "popover", .sheet = presents == "sheet" || presents == "stack" || presents == "footed" || presents == "both", .alert = presents == "alert"}; };
    if (!presents.empty() && arguments.Has("--window")) return App::RunView(argc, argv, {.body = {480, 560}, .program = "Presents"}, presenting());
    const std::filesystem::path resources = App::FindAssets();
    if (resources.empty() || !arguments.Value("--dump")) return std::fprintf(stderr, "StarterCheck: --dump <png>, with Assets from ExtractApple\n"), 2;
    if (extra) {
        const Rect item{150.0, arguments.Has("--low") ? 776.0 : 4.0, 24.0, 20.0};
        return App::DumpContent(arguments, resources, App::ExtraContent(resources, Extra(*extra == "panel"), item), {480, 800}, "Starter");
    }
    if (columns || stack) {
        App::WindowOptions window{.body = wide};
        std::string error;
        std::optional<App::WindowContent> content = App::PrepareView(resources, columns ? Element(Columns{}) : Element(Folders{}), {.fullKeyboardAccess = arguments.Has("--keys")}, window, &error);
        if (!content) return std::fprintf(stderr, "StarterCheck: %s\n", error.c_str()), 1;
        return App::DumpContent(arguments, resources, std::move(*content), wide, "Starter");
    }
    const bool gallery = arguments.Has("--gallery"), glass = arguments.Has("--glass"), table = arguments.Has("--table"), split = arguments.Has("--split");
    Element view = !presents.empty() ? Element(presenting()) : split ? Element(Mail{.lengthy = arguments.Has("--long"), .extends = arguments.Has("--extends"), .scoped = arguments.Has("--scopes"), .tabbed = std::stoi(arguments.Value("--tabs").value_or("0")), .custom = arguments.Has("--customize"), .customizing = arguments.Value("--customize") == "sheet"}) : glass ? Element(GlassScroll{.corner = arguments.Has("--rounded") ? 24.0 : 0.0}) : arguments.Has("--swipe") ? Element(Swiped{}) : arguments.Has("--find") ? Element(Written{}) : arguments.Has("--fonts") ? Element(Lettered{}) : arguments.Has("--fontpanel") ? Element(Picked{}) : arguments.Has("--places") ? Element(Places{}) : arguments.Has("--folders") ? Element(Browsed{}) : arguments.Has("--rich") ? Element(Styled{}) : arguments.Has("--desk") ? Element(Desk{}) : arguments.Has("--controls") ? Element(Controls{}) : gallery ? Element(Gallery{}) : arguments.Has("--links") ? Element(FormLinks{}) : arguments.Has("--groups") ? Element(GroupedTiles{}) : arguments.Has("--tiles") ? Element(Tiles{}) : table ? Element(FileTable{}) : arguments.Has("--languages") ? Element(Languages{}) : Element(StarterView{});
    if (arguments.Has("--disabled")) view = std::move(view).Disabled(true);
    return App::DumpContent(arguments, resources, App::ViewContent(resources, std::move(view), {.top = 32.0, .fullKeyboardAccess = arguments.Has("--keys")}), split ? Size{720, 440} : !presents.empty() ? Size{480, 560} : gallery || glass || table || arguments.Has("--controls") || arguments.Has("--swipe") ? Size{420, 360} : Size{360, 240}, "Starter");
} catch (const std::exception& e) {
    return std::fprintf(stderr, "StarterCheck: %s\n", e.what()), 1;
}
