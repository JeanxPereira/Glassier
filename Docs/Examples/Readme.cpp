// ReadmePictures --view glass|photos|counter|controls --dump <png> [--pictures <folder>] [--photo <file>] [--dark] [--framed] [--scale 2]: the views the README shows, drawn by the kit itself.
// Docs/Scripts/ReadmePictures.py makes the pictures of them.
#include <GlassierApp/App.h>
#include <GlassierApp/Dump.h>
#include <GlassierApp/SplitWindow.h>
#include <GlassierApp/ViewWindow.h>

#include <Glassier/Components/ColorSlider.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/UI.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace Glassier;
using namespace Glassier::UI;
using UI::Text;

constexpr Color kOrange{1.0f, 0.55f, 0.18f, 1.0f}, kGreen{0.2f, 0.78f, 0.35f, 1.0f}, kBlue{0.0f, 0.48f, 1.0f, 1.0f}, kRed{0.87f, 0.1f, 0.27f, 1.0f}, kWhite{1.0f, 1.0f, 1.0f, 1.0f};

using Photo = std::shared_ptr<const Image>;

Photo PhotoAt(const std::filesystem::path& file, int largest) {
    std::string error;
    Image image = LoadImageFile(file.wstring(), largest, &error);
    if (image.width == 0) std::fprintf(stderr, "ReadmePictures: %s\n", error.c_str()), image = Image::Make(8, 8);
    return std::make_shared<const Image>(std::move(image));
}

Element Mark(const std::string& symbol, double side = 38.0) { return SymbolImage(symbol, side * 0.45).Frame({.width = side, .height = side}); }
Element Round(const std::string& symbol, double side = 38.0) { return Mark(symbol, side).GlassEffect(Glass::Regular().Interactive(), Circle); }
template <class... Symbols>
Element Bar(double gap, const Symbols&... symbols) { return HStack(Center, gap, Mark(symbols)...).Padding(Runtime::EdgeInsets{0, 8, 0, 8}).GlassEffect(Glass::Regular().Interactive(), Capsule); }

// A capsule as wide as what holds it, where a button is only as wide as its title.
Element Wide(std::string title, Glass glass = Glass::Regular()) { return Text(std::move(title)).Font(Font::Body()).Frame({.minWidth = 0, .maxWidth = 4000, .minHeight = 38, .maxHeight = 38}).GlassEffect(glass.Interactive(), Capsule); }
Element Prominent(std::string title, Color color) { return Wide(std::move(title), Glass::Regular().Tint(color)).ForegroundStyle(kWhite); }

// What a control is for at the leading edge, the control at the trailing one.
Element Row(std::string title, Element control) { return HStack(Center, 8, Text(std::move(title)), Spacer(), std::move(control)); }
// Every row has one height, so the rows of two columns stand on the same lines.
Element Line(Element inside, double height = 38.0) { return std::move(inside).Frame({.minWidth = 0, .maxWidth = 4000, .minHeight = height, .maxHeight = height, .alignment = Alignment::Leading()}); }

const std::vector<Components::ColorStop>& Hues() {
    const auto rgb = [](int r, int g, int b) { return Color{r / 255.0f, g / 255.0f, b / 255.0f, 1.0f}; };
    static const std::vector<Components::ColorStop> stops = {{rgb(254, 31, 182), 0.0},  {rgb(255, 17, 105), 0.2},  {rgb(253, 41, 55), 0.32}, {rgb(255, 124, 54), 0.45},
                                                             {rgb(255, 236, 64), 0.66}, {rgb(213, 254, 96), 0.84}, {rgb(59, 230, 115), 1.0}};
    return stops;
}

Element Hue(State<double> hue, double width) {
    return Element(Components::ColorSliderView{Hues(), Components::ColorSliderGradientAt(Hues(), *hue), *hue, false, 0.1, [hue](double value, bool) mutable { hue = value; }}).Frame({.width = width});
}

// The glass by itself, over a photograph: what the kit is, and the controls beside it. Both columns are as wide and as tall.
struct GlassView {
    static constexpr double kColumn = 300.0, kGap = 20.0, kTall = 6 * 38.0 + 5 * kGap;
    State<bool> on = true;
    State<int> mode = 0;
    State<double> amount = 0.6, hue = 0.42;
    State<std::string> query = std::string();

    static Element Feature(const std::string& symbol, std::string title) {
        return HStack(Center, 12, SymbolImage(symbol, 15.0).ForegroundStyle(kBlue).Frame({.width = 24, .height = 24}), Text(std::move(title)));
    }
    Element About() {
        return VStack(Leading, 0, Text("Glassier").Font(Font::LargeTitle()).Bold(),
                      Text("A complete UI kit in the style of macOS 27.").Font(Font::Title3()).ForegroundStyle(HierarchicalLevel::Secondary).Padding(Runtime::EdgeInsets{6, 0, 0, 0}),
                      Spacer(),
                      VStack(Leading, 12, Feature("sidebar.left"_symbol, "Windows, toolbars and sidebars"), Feature("switch.2"_symbol, "Every control, light and dark"), Feature("desktopcomputer"_symbol, "Windows and Linux, in C++")),
                      Spacer(),
                      HStack(Center, 10, ActionButton("Get Started", [] {}).ButtonStyle(BorderedProminent), ActionButton("Documentation", [] {}).ButtonStyle(Bordered)).ControlSize(ExtraLarge))
            .Frame({.width = kColumn - 48, .height = kTall - 48, .alignment = Alignment::TopLeading()}).Padding(24).GlassEffect(Glass::Regular(), RoundedRectangle(34));
    }
    Element body() {
        auto controls = VStack(Leading, kGap,
                               Line(HStack(Center, 0, Round("chevron.left"_symbol), Spacer(), Bar(10, "square.and.arrow.up"_symbol, "heart"_symbol, "slider.horizontal.3"_symbol), Spacer(), Round("plus"_symbol), Spacer(),
                                           Mark("checkmark"_symbol).ForegroundStyle(kWhite).GlassEffect(Glass::Regular().Tint(kBlue).Interactive(), Circle))),
                               Line(HStack(Center, 12, Prominent("Continue", kBlue), Wide("Not Now"))),
                               Line(Hue(hue, kColumn)),
                               Line(HStack(Center, 20, Switch(on).ControlSize(Large), Slider(amount).ControlSize(Large))),
                               Line(HStack(Center, 0, SegmentedControl({"Day", "Sunset", "Night"}, mode, SegmentedControlMorphology::Navigation).ControlSize(ExtraLarge), Spacer(), Round("ellipsis"_symbol))),
                               Line(EditedSearchField("Search", query)));
        return HStack(Center, 110, About(), std::move(controls).Frame({.width = kColumn, .height = kTall})).Frame({.minWidth = 0, .maxWidth = 4000, .minHeight = 0, .maxHeight = 4000});
    }
};

// A library of photographs: the one it shows goes on under the sidebar and the toolbar.
struct PhotosView {
    std::vector<Photo> photos;   // the large one, then those of the grid
    State<std::string> place = std::string("favorites"), query = std::string();

    Element Cover() {
        return Picture(photos.front()).Frame({.minWidth = 0, .maxWidth = 4000, .minHeight = 432, .maxHeight = 432}).BackgroundExtensionEffect()
            .Overlay(HStack(Bottom, 12, VStack(Leading, 4, Text("Golden Gate").Font(Font::LargeTitle()).Bold(), Text("San Francisco, California").Font(Font::Title3())).ForegroundStyle(kWhite), Spacer(),
                            Round("heart"_symbol, 36), Round("square.and.arrow.up"_symbol, 36), ActionButton("Play", "play.fill"_symbol, [] {}).ButtonStyle(GlassProminent).ControlSize(ExtraLarge))
                         .Padding(22), Alignment::BottomLeading());
    }
    Element body() {
        std::vector<Element> row;
        for (std::size_t i = 1; i < photos.size(); ++i) row.push_back(Picture(photos[i], 16.0).Frame({.minWidth = 0, .maxWidth = 4000, .minHeight = 138, .maxHeight = 138}));
        Element page = ScrollContainer{{}, VStack(Leading, 0, Cover(), VStack(Leading, 14, Text("More from This Place").Font(Font::Title2()).Bold(), HStack({Center, 14.0}, std::move(row))).Padding(22))};
        page = std::move(page).IgnoresSafeArea(EdgeSet::Top);
        return NavigationSplitView{
            .sidebar = SidebarList({{.items = {{"library", "Library", "photo.on.rectangle"_symbol}, {"favorites", "Favorites", "heart"_symbol}, {"recent", "Recently Saved", "clock"_symbol}, {"map", "Map", "map"_symbol}}},
                                    {.title = "Albums", .items = {{"bridges", "Bridges", "rectangle.stack"_symbol}, {"coast", "Coast", "water.waves"_symbol}, {"night", "Night", "moon"_symbol}}},
                                    {.title = "Shared", .items = {{"weekend", "Weekend Group", "person.2"_symbol}, {"family", "Family", "house"_symbol}}}},
                                   place, {.search = query}),
            .detail = std::move(page),
            .title = "",
            .navigation = {ToolbarSymbolItem("chevron.backward"_symbol, [] {}), ToolbarSymbolItem("chevron.forward"_symbol)},
            .actions = {ToolbarSymbolItem("info.circle"_symbol, [] {}, false), ToolbarSymbolItem("ellipsis"_symbol, [] {}, false)},
            .sidebarWidth = {.minimum = 200, .ideal = 220, .maximum = 300}};
    }
};

// The controls in the capsules of the large sizes, on plates of a material: three rows each, every one from edge to edge.
struct ControlsView {
    static constexpr double kInside = 300.0;
    State<bool> on = true, checked = true;
    State<int> size = 1, span = 1, sort = 1, shown = 0;
    State<double> volume = 0.62, copies = 2.0, hue = 0.55;
    State<std::string> query = std::string();

    static Element Plate(std::string title, Element first, Element second, Element third) {
        return VStack(Leading, 14, Text(std::move(title)).Font(Font::Headline()), Line(std::move(first)), Line(std::move(second)), Line(std::move(third))).Frame({.width = kInside}).Padding(22).Background(FillMaterial::Regular, RoundedRectangle(30));
    }
    static Element Ring(double value, const char* said, Color color) { return Gauge(value, {.style = GaugeStyle::AccessoryCircularCapacity, .maximum = 100, .currentValueLabel = said, .gradient = {color}}); }

    Element body() {
        auto buttons = Plate("Buttons", HStack(Center, 12, Prominent("Continue", kBlue), Wide("Not Now")), HStack(Center, 12, Wide("Duplicate"), Prominent("Delete", kRed)),
                             HStack(Center, 0, Round("play.fill"_symbol), Spacer(), Round("heart"_symbol), Spacer(), Round("square.and.arrow.up"_symbol), Spacer(), Round("plus"_symbol), Spacer(), Round("ellipsis"_symbol)));
        auto selection = Plate("Selection", Row("Notifications", Switch(on).ControlSize(Large)), SegmentedControl({"Days", "Weeks", "Months", "Years"}, span).ControlSize(ExtraLarge),
                               HStack(Center, 0, RadioButton("Small", size, 0), Spacer(), RadioButton("Medium", size, 1), Spacer(), Checkbox("Hidden files", checked)));
        auto values = Plate("Values", HStack(Center, 10, SymbolImage("speaker.fill"_symbol, 13.0), Slider(volume), SymbolImage("speaker.wave.3.fill"_symbol, 13.0)), Hue(hue, kInside), ProgressBar(0.62));
        auto fields = Plate("Fields", EditedSearchField("Search", query), Row("Sort by", PopUpButton({"Name", "Date Modified", "Size"}, sort).ControlSize(ExtraLarge)),
                            Row("Copies", HStack(Center, 8, Text(std::format("{:.0f}", *copies)), Stepper(copies, 1, 99))));
        auto bars = Plate("Toolbars and Menus", HStack(Center, 0, Bar(14, "bold"_symbol, "italic"_symbol, "underline"_symbol), Spacer(), Bar(14, "paperclip"_symbol, "photo"_symbol)),
                          HStack(Center, 0, SegmentedControl({"Icons", "List", "Gallery"}, shown, SegmentedControlMorphology::Navigation).ControlSize(ExtraLarge), Spacer(), Round("magnifyingglass"_symbol)),
                          Row("Arrange", MenuButton("Options", {MenuItem{.title = "Share"}, MenuItem{.title = "Copy"}}).ControlSize(ExtraLarge)));
        auto gauges = VStack(Leading, 14, Text("Gauges").Font(Font::Headline()),
                             Line(HStack(Center, 0, Ring(72, "72", kBlue), Spacer(), Ring(35, "35", kGreen), Spacer(), Ring(88, "88", kOrange), Spacer(), Ring(54, "54", kRed)), 2 * 38.0 + 14.0),
                             Line(HStack(Center, 12, Text("Storage"), Gauge(0.6, {.style = GaugeStyle::AccessoryLinearCapacity}))))
                          .Frame({.width = kInside}).Padding(22).Background(FillMaterial::Regular, RoundedRectangle(30));
        return VStack(Center, 20, HStack(Top, 20, std::move(buttons), std::move(selection), std::move(values)), HStack(Top, 20, std::move(fields), std::move(bars), std::move(gauges)))
            .Frame({.minWidth = 0, .maxWidth = 4000, .minHeight = 0, .maxHeight = 4000});
    }
};

struct CounterView {
    State<int> count = 3;

    Element body() {
        return VStack(Center, 16, Text(std::format("Pressed {} times", *count)),
                      ActionButton("Press", [*this] { count += 1; })
                          .ButtonStyle(GlassProminent)
                          .ControlSize(ExtraLarge));
    }
};

} // namespace

int main(int argc, char** argv) {
    const App::Arguments arguments(argc, argv);
    const std::filesystem::path resources = App::FindAssets();
    if (resources.empty() || !arguments.Value("--dump")) return std::fprintf(stderr, "ReadmePictures: --view <name> --dump <png>, with Assets from ExtractApple\n"), 2;
    const std::string view = arguments.Value("--view").value_or("photos");
    if (view == "counter") return App::DumpContent(arguments, resources, App::ViewContent(resources, CounterView{}, {.top = 32.0}), {360, 240}, "ReadmePictures");
    if (view == "controls") return App::DumpContent(arguments, resources, App::ViewContent(resources, ControlsView{}), {1152, 552}, "ReadmePictures");
    const std::filesystem::path pictures = arguments.Value("--pictures").value_or("");
    if (view == "glass") return App::DumpContent(arguments, resources, App::ViewContent(resources, GlassView{}), {800, 460}, "ReadmePictures");
    PhotosView photos;
    for (const char* name : {arguments.Theme() == Appearance::Dark ? "Night.png" : "Day.png", "1.png", "2.png", "3.png"}) photos.photos.push_back(PhotoAt(pictures / name, photos.photos.empty() ? 3000 : 1200));
    return App::DumpContent(arguments, resources, App::ViewContent(resources, std::move(photos)), {1080, 680}, "ReadmePictures", App::UnifiedToolbar());
}
