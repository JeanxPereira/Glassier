#pragma once

// The Liquid Glass screen (the demo's --liquid-glass, the settings window's Appearance pane): System Settings > Appearance > Liquid Glass as macOS 27.2.1 draws it. The screen
// is AppearancePreferencesFramework's (a private framework of the shared cache; Notes Settings\LiquidGlassPreview.md): a heading,
// a card of 268 x 180 points scrolling a photograph and its text under a toolbar of glass (a fused pair of icon-only buttons, a
// circular icon-only button, a search label), and under the card the slider that moves the clear / tinted preference
// (GlassDiffusionKey) handed to everything below the root through the environment, with a symbol at each end.
//
// What is read is marked by the framework's addresses beside the constants; what is not stays a named seam in `seams`:
//   AppearancePreviewAssets  the photographs of the card (apple-park, architecture, pond, rainbow) are the framework's catalog images:
//                            rainbow is a deepmap2 bitmap; apple-park, architecture and pond are HEIF files that CoreUI hands to
//                            ImageIO, whose decode is not read: the platform's decoder reads them (AppearancePhoto.h). Its strings are
//                            its bundle's Localizable table. Without a photograph the one
//                            the framework embeds in its binary (EmbeddedPhoto.png, a toy dog by a pond) stands in; without that, a
//                            plain placeholder; without the strings, the keys, which are the English strings. The host's subtitle is
//                            the System Settings extension's, not in the corpus: the sentence is the owner's photograph of the screen.
//   TextStyleSizes           the point sizes of .title3 and .body on macOS are SwiftUI's and are not read here: 15 and 13.
//   TextWeight               the labels' painter draws the body description's weight only: the semibold and bold titles are
//                            drawn regular.
//   ToolbarSearchLabel       the search item is a label (magnifyingglass and "Search" in a toolbar section); a search field leaf
//                            stands for its frame in its group's platter and the label is drawn over it.
//   IconOnlyLabel            Label("", systemImage:) is drawn by Button("", symbol): no spacing for the empty title (EmptyTitle).
//   SliderEndLabels          where a SwiftUI slider puts its minimum and maximum value labels on macOS is not read: a symbol box
//                            of 16 points and a gap of 6 at each end, the slider between.
//   SectionImageAspect       a section's photograph is `Image(id).resizable().clipShape(..).padding(.vertical, 16)` with no frame: the
//                            height a resizable image takes for a proposed width is not read; the asset's aspect is taken (3:2 without it).
//   CardBackground           nothing is drawn behind the card's content.
//   ScrollEdgeEffect         the ScrollView's .scrollEdgeEffectStyle(.soft, for: .top) (0x2612e1534's modifier chain) softens the content
//                            under the toolbar; what it draws is SwiftUI's and is not read: nothing is drawn.
//   PreviewIntro             the card's opening peek runs on the window's clock (ScrollPeek.h: the flag at 0.08 s, the content's .offset(y:) to -52 at 1.3 s,
//                            back to 0 at 3.5 s, under .animation(.spring(response: 2.0, dampingFraction: 0.82)); cancelled by a scroll); what is
//                            not read, PeekFlagFrame, PeekEnvironment and PeekOtherReaders (ScrollPeek.h), stays open, and PeekWheelPhase: whether a
//                            wheel's line scroll is a scroll phase that cancels the peek is not read (the demo cancels it).
//   ScrollIndicatorFlash, ScrollIndicatorFadeCurve, ScrollIndicatorExpand, ScrollIndicatorDrag, ScrollIndicatorPixels  (ScrollIndicator.h).
//   WheelLines, PreciseWheel, SnapBackStart, MomentumStretched, MomentumTolerance, MomentumBas, RubberbandRounding  (ScrollPhysics.h).
//   TouchpadDirection, TouchpadHorizontal, TouchpadUnverified  (Platform\TouchpadInput.h).
//
// Kept in a header so the tests can lay it out and drive it without a window or a GPU (LiquidGlassPreview::Layout, OnPointer).
#include <GlassierApp/Photograph.h>

#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Paragraph.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/ScrollIndicator.h>
#include <Glassier/Runtime/ScrollPeek.h>
#include <Glassier/Components/SymbolBounce.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/GlassButtonLayers.h>
#include <Glassier/Components/SearchFieldLayers.h>
#include <Glassier/Components/SearchFieldScene.h>
#include <Glassier/Components/SliderLayers.h>
#include <Glassier/Components/Slider.h>
#include <Glassier/Components/SliderScene.h>
#include <Glassier/Components/Toolbar.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Runtime/Parallel.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Content.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <tuple>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::App {

//@own: the demo window's body for this screen, in points: the heading, the subtitle, the card and the slider row
inline constexpr Size kLiquidGlassBody{320.0, 356.0};

// The card (GlassStylePreviewView.body 0x2612df668, style 0, the one System Settings shows: 0x4070C00000000000 is 268.0 and
// 0x4066800000000000 is 180.0; the hero's height 152.0 is 0x2612df7b8's).
inline constexpr double kLiquidGlassCardWidth = 268.0;
inline constexpr double kLiquidGlassCardHeight = 180.0;
inline constexpr double kLiquidGlassHeroHeight = 152.0;
// RoundedRectangle(cornerRadius: 16, style: .continuous): FMOV V0.2D, #16.0 at 0x2612dfd4c; the sections' photographs the same
// (0x2612e6244).
inline constexpr double kLiquidGlassCardCorner = 16.0;
// The toolbar: .frame(height: 36) (0x4042000000000000), .padding(.top, 8) .padding(.horizontal, 8) .padding(.bottom, 8)
// (FMOV D0, #8.0 at 0x2612e1434, 0x2612e1480, 0x2612e14cc).
inline constexpr double kLiquidGlassToolbarHeight = 36.0;
inline constexpr double kLiquidGlassToolbarPadding = 8.0;
// contentMargins(.top, 52, for: .scrollIndicators) 0x404A000000000000 and (.bottom, 16) 0x4030000000000000 (0x2612e1b90, 0x2612e1c30).
inline constexpr double kLiquidGlassIndicatorTop = 52.0;
inline constexpr double kLiquidGlassIndicatorBottom = 16.0;
// The picker (GlassStylePicker.body): the card padded .bottom 12 (FCSEL D0, D8 = 12.0 at 0x2612dafe8) and the slider row 12 tall
// (CSEL X20 = 0x4028000000000000 at 0x2612db07c).
inline constexpr double kLiquidGlassCardBottomPadding = 12.0;
inline constexpr double kLiquidGlassSliderRowHeight = 12.0;
// The text block: .padding(.all, 16) (FMOV D0, #16.0 at 0x2612e2b18), VStack(alignment: .leading, spacing: 8) (0x4020000000000000
// at 0x2612e2adc), a section's photograph .padding(.vertical, 16) (0x2612e6288), the title's .padding(.bottom, -4) and the
// subtitle's +4 (0x2612e4030, 0x2612e4228).
inline constexpr double kLiquidGlassTextPadding = 16.0;
inline constexpr double kLiquidGlassStackSpacing = 8.0;
inline constexpr double kLiquidGlassSectionImagePadding = 16.0;
//@own: the card's title3 and body point sizes (seam TextStyleSizes), the heading's and the subtitle's
inline constexpr double kLiquidGlassTitleSize = 15.0;
inline constexpr double kLiquidGlassBodySize = 13.0;
//@own: the slider's end symbol boxes and gaps (seam SliderEndLabels), the body's margin above the heading
inline constexpr double kLiquidGlassEndLabel = 16.0;
inline constexpr double kLiquidGlassEndGap = 6.0;
inline constexpr double kLiquidGlassTop = 60.0;

// The strings the framework holds (__cstring 0x2613c6bf0..0x2613c6e90; "The Pond" and "The Rainbow" are small strings in the code).
inline constexpr const char* kLiquidGlassHeading = "Liquid Glass";
//@own: the host's subtitle, read from the owner's photograph of the screen: the System Settings extension is not in the corpus
inline constexpr const char* kLiquidGlassSubtitle = "Slide from clear to tinted to reveal content beneath or add more opacity.";
inline constexpr const char* kLiquidGlassCardTitle = "Welcome to Apple Park";
inline constexpr const char* kLiquidGlassCardSubtitle = "Cupertino, California";
inline constexpr const char* kLiquidGlassCardDescription =
    "Learn about the design and history of Apple Park, and discover its unique nature and beauty.";
struct LiquidGlassSectionText {
    const char* image;
    const char* title;
    const char* body;
};
inline constexpr std::array<LiquidGlassSectionText, 3> kLiquidGlassSections{{
    {"architecture", "The Architecture",
     "Apple Park was made for walking and exploring. The innovative design elements emphasize openness and connection to nature."},
    {"pond", "The Pond", "With gently lapping waves and a surrounding of trees, it\xE2\x80\x99s one of the most serene spots on campus."},
    {"rainbow", "The Rainbow",
     "One of the most iconic features of Apple Park, the Rainbow brings much joy to all who experience it."},
}};
// The symbols of the toolbar (0x2612e6ec8, 0x2612e66f8) and of the slider's ends (0x2612dc690 "none", 0x2612dc7d0 "fill").
inline constexpr const char* kLiquidGlassShareSymbol = "square.and.arrow.up"_symbol;
inline constexpr const char* kLiquidGlassMoreSymbol = "ellipsis"_symbol;
inline constexpr const char* kLiquidGlassCopySymbol = "square.on.square"_symbol;
inline constexpr const char* kLiquidGlassClearSymbol = "capsule.on.rectangle.liquid.glass"_symbol;
inline constexpr const char* kLiquidGlassTintedSymbol = "capsule.on.rectangle.fill"_symbol;
inline constexpr const char* kLiquidGlassSearchPlaceholder = "Search";
inline constexpr const char* kLiquidGlassSearchSymbol = "magnifyingglass"_symbol;

// The toolbar's buttons, in the draw list's order: Share, More, Copy.
inline constexpr std::size_t kLiquidGlassButtonCount = 3;

// What the pointer changes: each button's interaction state, the slider's, and the slider's value (the preference's amount).
struct LiquidGlassState {
    std::array<Components::InteractionState, kLiquidGlassButtonCount> buttons{};
    Components::InteractionState slider = Components::InteractionState::Idle;
    // NSGlassTintAmount's value when the default is absent (GlassTintAmountDefault, read).
    double amount = Components::GlassTintAmountDefault;
};

// The photographs the screen uses (the framework's catalog images: apple-park, architecture, pond, rainbow), the photograph it
// embeds, and its English strings.
struct AppearancePreviewAssets {
    std::optional<Image> applePark;
    std::optional<Image> architecture;
    std::optional<Image> pond;
    std::optional<Image> rainbow;
    std::optional<Image> embedded;
    // The framework's bundle, whose Localizable table holds the preview's strings under their English text.
    std::shared_ptr<const Glassier::Asset::Bundle> bundle;

    //@own: the catalog image of a name (apple-park, architecture, pond, rainbow), null when it is not loaded
    const Image* Catalog(const std::string& name) const {
        const std::optional<Image>* image = name == "apple-park" ? &applePark
                                            : name == "architecture" ? &architecture
                                            : name == "pond" ? &pond
                                            : name == "rainbow" ? &rainbow
                                                                : nullptr;
        return image != nullptr && image->has_value() ? &**image : nullptr;
    }

    //@own: whether any photograph or string was loaded
    bool Any() const { return applePark || architecture || pond || rainbow || embedded || bundle != nullptr; }

    //@own: a string of the framework's table for the user's languages: its key is the English string, so a key the table lacks stands for itself
    std::string Text(const std::string& key) const { return bundle ? bundle->Localized(key).text : key; }

    //@own: the four of the framework's catalog, and the one in its binary from Assets/Extracted; each absent one stays unset
    static AppearancePreviewAssets Load(const std::filesystem::path& appleDir) {
        AppearancePreviewAssets assets;
        // Each decode is independent and took about 30 ms (156 ms for the five one after the other, GlassierDemo --startup-trace).
        std::array<std::future<std::optional<Image>>, 5> photos;
        const char* const names[5] = {"apple-park", "architecture", "pond", "rainbow", "embedded"};
        for (std::size_t i = 0; i < photos.size(); ++i)
            photos[i] = std::async(std::launch::async, [&appleDir, name = names[i]]() -> std::optional<Image> {
                std::string ignored;
                Image image = Glassier::App::LoadStagePhoto(appleDir, {name, {}}, 0, &ignored);
                return image.width > 0 ? std::optional(std::move(image)) : std::nullopt;
            });
        assets.applePark = photos[0].get();
        assets.architecture = photos[1].get();
        assets.pond = photos[2].get();
        assets.rainbow = photos[3].get();
        assets.embedded = photos[4].get();
        std::string reason;
        assets.bundle = Glassier::Asset::Bundle::Open(Glassier::Asset::AppearancePreferences(appleDir), &reason);
        return assets;
    }
};

// Where the screen is laid in its body: its top, and whether its heading and subtitle are its own to draw.
struct LiquidGlassPlacement {
    double top = kLiquidGlassTop;
    bool heading = true;
};

// A line of text placed in the body, in points.
struct LiquidGlassText {
    enum class Role { Heading, Subtitle, CardTitle, CardSubtitle, CardDescription, SectionTitle, SectionBody };
    Role role = Role::Heading;
    std::string text;
    Rect frame;                // the line's box; for the card's content in body points, the part outside the card is clipped
    double pointSize = 13.0;
    Components::HierarchicalLevel level = Components::HierarchicalLevel::Primary;
    bool inCard = false;
    std::string place = {};    // its id in the layout
};

// A photograph placed in the body, in points (its part outside the card is clipped).
struct LiquidGlassImage {
    std::string name;
    Rect frame;
    double corner = 0.0;
};

// A symbol at one end of the slider.
struct LiquidGlassEndSymbol {
    std::string name;
    Rect frame;
    double scale = 1.0;   // its bounce's (SymbolBounce.h) about its centre
};

// The screen laid out: the scenes the painters take, in body points at `scale`, and what the card and the texts hold.
struct LiquidGlassLayout {
    Rect card;
    double cardCorner = kLiquidGlassCardCorner;
    double contentHeight = 0.0;
    double scrollOffset = 0.0;
    double indicatorAlpha = 1.0; // the knob's fade (ScrollIndicator.h)
    Components::ScrollIndicatorKnob indicator;
    Rect indicatorFrame;       // the knob in body points
    std::vector<LiquidGlassText> texts;
    std::vector<LiquidGlassImage> images;
    std::vector<LiquidGlassEndSymbol> endSymbols;
    LiquidGlassEndSymbol searchSymbol;   // the search label's magnifying glass, in the search item's frame
    LiquidGlassText searchText;          // the search label's "Search"
    Components::GlassButtonScene buttons;
    Components::SearchFieldScene field;
    Components::SliderScene slider;
    Runtime::DrawList toolbarList, sliderList;
    std::vector<std::string> seams;
};

namespace LiquidGlassDetail {

//@own: the coverage of a rounded rectangle (circular corners) at a pixel centre, one pixel of anti-aliasing at the edge
inline double RoundedCoverage(double px, double py, double x0, double y0, double x1, double y1, double radius) {
    const double cx = (x0 + x1) / 2.0, cy = (y0 + y1) / 2.0;
    const double hx = (x1 - x0) / 2.0 - radius, hy = (y1 - y0) / 2.0 - radius;
    const double dx = std::abs(px - cx) - hx, dy = std::abs(py - cy) - hy;
    const double outside = std::hypot(std::max(dx, 0.0), std::max(dy, 0.0));
    const double inside = std::min(std::max(dx, dy), 0.0);
    return std::clamp(0.5 - (outside + inside - radius), 0.0, 1.0);
}

//@own: a source pixel by bilinear sampling at fractional coordinates, clamped to the edge (premultiplied)
inline void Sample(const Image& source, double u, double v, float out[4]) {
    u = std::clamp(u, 0.0, static_cast<double>(source.width - 1));
    v = std::clamp(v, 0.0, static_cast<double>(source.height - 1));
    const int x0 = static_cast<int>(u), y0 = static_cast<int>(v);
    const int x1 = std::min(x0 + 1, source.width - 1), y1 = std::min(y0 + 1, source.height - 1);
    const float fx = static_cast<float>(u - x0), fy = static_cast<float>(v - y0);
    const float* a = source.Pixel(x0, y0);
    const float* b = source.Pixel(x1, y0);
    const float* c = source.Pixel(x0, y1);
    const float* d = source.Pixel(x1, y1);
    for (int k = 0; k < 4; ++k) out[k] = (a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy;
}

//@own: the destination pixel (x, y) of a `width` x `height` image made from `source` stretched to it: the mean of the source pixels it covers (premultiplied, fractional edges weighted), or a bilinear sample where it covers less than a source pixel
inline void Average(const Image& source, int x, int y, int width, int height, float out[4]) {
    const double sx0 = static_cast<double>(x) * source.width / width, sx1 = static_cast<double>(x + 1) * source.width / width;
    const double sy0 = static_cast<double>(y) * source.height / height, sy1 = static_cast<double>(y + 1) * source.height / height;
    if (sx1 - sx0 <= 1.0 || sy1 - sy0 <= 1.0) {
        Sample(source, (sx0 + sx1) / 2.0 - 0.5, (sy0 + sy1) / 2.0 - 0.5, out);
        return;
    }
    double sum[4] = {0.0, 0.0, 0.0, 0.0}, weight = 0.0;
    for (int j = static_cast<int>(std::floor(sy0)); j < std::min(source.height, static_cast<int>(std::ceil(sy1))); ++j) {
        const double wy = std::min<double>(j + 1, sy1) - std::max<double>(j, sy0);
        for (int i = static_cast<int>(std::floor(sx0)); i < std::min(source.width, static_cast<int>(std::ceil(sx1))); ++i) {
            const double w = wy * (std::min<double>(i + 1, sx1) - std::max<double>(i, sx0));
            const float* p = source.Pixel(i, j);
            for (int k = 0; k < 4; ++k) sum[k] += p[k] * w;
            weight += w;
        }
    }
    for (int k = 0; k < 4; ++k) out[k] = weight > 0.0 ? static_cast<float>(sum[k] / weight) : 0.0f;
}

} // namespace LiquidGlassDetail

// The screen's state, its layout and its painters. The pointer reaches it from the host's thread under a lock; the layout and the
// painting run on the thread that paints.
class LiquidGlassPreview {

public:
    //@own: the screen over a measure for its labels (the system font's, or a test's) and the photographs it may use
    explicit LiquidGlassPreview(std::shared_ptr<const Components::LabelMeasure> measure = nullptr, AppearancePreviewAssets assets = {})
        : measure_(std::move(measure)), assets_(std::move(assets)) {}

    //@own: the description of the toolbar: the pair of icon-only buttons in a container, the circular icon-only button, the search label (the toolbar's controls extraLarge, as AppKit sizes them)
    static Runtime::Element ToolbarDescription(const LiquidGlassState& state, Appearance appearance, double scale,
                                               std::shared_ptr<const Components::LabelMeasure> measure) {
        using namespace Components;
        // ControlGroup { Section { Share, More } Section { Copy } Section { search label } } in ToolbarControlGroupStyle: ToolbarView's
        // HStack(spacing: 8) of one ToolbarPlatterView per section (Components\Toolbar.h).
        Runtime::Element pair = ToolbarGroup(Button("", kLiquidGlassShareSymbol, state.buttons[0]), Button("", kLiquidGlassMoreSymbol, state.buttons[1]));
        Runtime::Element copy = ToolbarGroup(std::move(Button("", kLiquidGlassCopySymbol, state.buttons[2]))
                                                 .Environment<ButtonBorderShapeKey>(ButtonBorderShape::Circle()));
        // The search item is a label in a toolbar section, not an NSSearchToolbarItem: a field leaf stands for its frame (seam
        // ToolbarSearchLabel), in the group's platter, which is its glass.
        Runtime::Element search = ToolbarGroup(SearchFieldView{kLiquidGlassSearchPlaceholder, {}, false, false, false, false});
        return std::move(Toolbar(std::move(pair), std::move(copy), std::move(search)))
            .Environment<GlassDiffusionKey>(GlassDiffusion::Amount(static_cast<float>(state.amount)))
            .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle())
            .Environment<LabelMeasureKey>(std::move(measure))
            .Environment<AppearanceKey>(appearance)
            .Environment<DisplayScaleKey>(scale);
    }

    //@own: the slider's description: the slider alone, the preference in the environment as its value
    static Runtime::Element SliderDescription(const LiquidGlassState& state, Appearance appearance, double scale,
                                              std::shared_ptr<Components::SliderValueMotion> motion) {
        using namespace Components;
        return std::move(Runtime::Element(SliderView{state.amount, 0.0, state.slider, 0, std::move(motion)}))
            .Environment<GlassDiffusionKey>(GlassDiffusion::Amount(static_cast<float>(state.amount)))
            .Environment<AppearanceKey>(appearance)
            .Environment<DisplayScaleKey>(scale);
    }

    //@own: the whole screen laid out for the body: the texts and photographs placed, the card scrolled to its end, the toolbar and the slider through the Runtime
    LiquidGlassLayout Layout(Size bodyPoints, Appearance appearance, double scale) {
        using Role = LiquidGlassText::Role;
        const LiquidGlassState state = State();
        LiquidGlassLayout layout;
        const Components::LabelMeasure* measure = measure_.get();
        std::vector<std::string> measureSeams;
        // A paragraph broken once per text, size, scale and width (the layout is a pure function of them): a scrolled frame lays the same text out again and again otherwise.
        const auto paragraph = [&](const std::string& text, double size, double width, std::vector<std::string>& seams) {
            auto found = paragraphs_.find(std::make_tuple(text, size, scale, width));
            if (found != paragraphs_.end()) {
                seams.insert(seams.end(), found->second.second.begin(), found->second.second.end());
                return found->second.first;
            }
            std::vector<std::string> own;
            Components::ParagraphLayout laid = Components::LayoutParagraph(*measure, text, size, scale, width, own);
            seams.insert(seams.end(), own.begin(), own.end());
            paragraphs_.emplace(std::make_tuple(text, size, scale, width), std::make_pair(laid, std::move(own)));
            return laid;
        };
        const double cardX = std::round((bodyPoints.width - kLiquidGlassCardWidth) / 2.0);
        // The screen's column: the heading and the subtitle, when the host does not draw them, the card, and the slider's row 12 under it.
        std::vector<Runtime::Element> column;
        if (placement_.heading) {
            column.push_back(Lines("heading", paragraph(assets_.Text(kLiquidGlassHeading), kLiquidGlassBodySize, kLiquidGlassCardWidth, measureSeams),
                                   {Role::Heading, {}, {}, kLiquidGlassBodySize, Components::HierarchicalLevel::Primary, false}, layout.texts));
            column.push_back(Lines("subtitle", paragraph(kLiquidGlassSubtitle, kLiquidGlassBodySize, kLiquidGlassCardWidth, measureSeams),
                                   {Role::Subtitle, {}, {}, kLiquidGlassBodySize, Components::HierarchicalLevel::Secondary, false}, layout.texts)
                                 .Padding(Runtime::EdgeInsets{4.0, 0.0, 12.0, 0.0}));
        }
        column.push_back(Runtime::Place("card", kLiquidGlassCardWidth, kLiquidGlassCardHeight));
        column.push_back(Runtime::HStack({.spacing = kLiquidGlassEndGap}, Runtime::Place("clear", kLiquidGlassEndLabel, kLiquidGlassEndLabel),
                                         SliderDescription(state, appearance, scale, sliderTracker_.Motion()),
                                         Runtime::Place("tinted", kLiquidGlassEndLabel, kLiquidGlassEndLabel))
                             .Frame(kLiquidGlassCardWidth, kLiquidGlassSliderRowHeight)
                             .Padding(Runtime::EdgeSet::Top, kLiquidGlassCardBottomPadding));
        Runtime::Graph screen(Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, std::move(column)));
        screen.Update();
        screen.Layout({kLiquidGlassCardWidth, bodyPoints.height});
        const std::map<std::string, Rect> places = screen.Frames();
        const Point origin{cardX, placement_.top};
        const auto at = [&](const std::string& id) {
            const Rect& r = places.at(id);
            return Rect{origin.x + r.x, origin.y + r.y, r.width, r.height};
        };
        for (LiquidGlassText& line : layout.texts) line.frame = at(line.place);
        layout.card = at("card");

        // The card's content in its own coordinates (top 0), moved by the scroll offset into the body: a scroll changes nothing else of it.
        if (!content_ || content_->scale != scale) content_ = ContentAt(scale, paragraph);
        measureSeams.insert(measureSeams.end(), content_->seams.begin(), content_->seams.end());
        layout.contentHeight = content_->height;
        // The ScrollView's position: the offset held to the content and the stretch past an end (ScrollPhysics.h); the content
        // is drawn at their sum, the knob at the offset.
        {
            std::lock_guard<std::mutex> lock(mutex_);
            scroll_.SetGeometry({layout.card.width, layout.card.height}, {layout.card.width, layout.contentHeight});
            pointsPerPixel_ = 1.0 / scale;
            if (scrollRequest_) scroll_.SetOffset(*scrollRequest_), scrollRequest_.reset();
            // The content wrapper's .offset(y:) (the peek, negative: up) moves what is drawn and not the scroll position the knob follows.
            layout.scrollOffset = scroll_.Position().y - peek_.Offset();
            layout.indicatorAlpha = fadeAlpha_;
            layout.indicator = scroll_.Indicator(kLiquidGlassIndicatorTop, kLiquidGlassIndicatorBottom);
            cardFrame_ = layout.card;
        }
        const auto placed = [&](auto item) {
            item.frame.x += layout.card.x;
            item.frame.y = layout.card.y + item.frame.y - layout.scrollOffset;
            return item;
        };
        for (const LiquidGlassText& text : content_->texts) layout.texts.push_back(placed(text));
        for (const LiquidGlassImage& image : content_->images) layout.images.push_back(placed(image));
        if (layout.indicator.visible) {
            layout.indicatorFrame = {layout.card.x + layout.card.width - layout.indicator.rightInset - layout.indicator.width,
                                     layout.card.y + layout.indicator.y, layout.indicator.width, layout.indicator.length};
        }

        // The toolbar over the card's top, inset by its padding; the root is offered the width the padding leaves.
        const Point toolbarOrigin{layout.card.x + kLiquidGlassToolbarPadding, layout.card.y + kLiquidGlassToolbarPadding};
        if (!toolbar_ || !toolbar_->For(state, appearance, scale, toolbarOrigin)) toolbar_ = ToolbarAt(state, appearance, scale, toolbarOrigin);
        layout.toolbarList = toolbar_->list;
        layout.buttons = toolbar_->buttons;
        layout.field = toolbar_->field;
        layout.searchSymbol = toolbar_->searchSymbol;
        layout.searchText = toolbar_->searchText;
        layout.sliderList = screen.Draw();
        layout.slider = Components::SliderSceneOf(layout.sliderList, origin, scale, now_);
        layout.endSymbols.push_back({kLiquidGlassClearSymbol, at("clear"), bounces_[0].Scale(now_)});
        layout.endSymbols.push_back({kLiquidGlassTintedSymbol, at("tinted"), bounces_[1].Scale(now_)});
        for (const char* seam : {"TextStyleSizes", "TextWeight", "ToolbarSearchLabel", "IconOnlyLabel", "SliderEndLabels",
                                 "SectionImageAspect", "CardBackground", "ScrollEdgeEffect", "PreviewIntro", "PeekFlagFrame",
                                 "PeekEnvironment", "PeekOtherReaders", "PeekWheelPhase", "ScrollIndicatorFlash",
                                 "ScrollIndicatorFadeCurve", "ScrollIndicatorExpand", "ScrollIndicatorDrag", "ScrollIndicatorPixels",
                                 "WheelLines", "PreciseWheel", "SnapBackStart", "MomentumStretched", "MomentumTolerance", "MomentumBas",
                                 "RubberbandRounding", "TouchpadDirection", "TouchpadHorizontal", "TouchpadUnverified"})
            layout.seams.emplace_back(seam);
        if (!(assets_.applePark && assets_.architecture && assets_.pond && assets_.rainbow && assets_.bundle))
            layout.seams.emplace_back("AppearancePreviewAssets");
        for (const std::string& seam : measureSeams) {
            const std::string name = seam.substr(0, seam.find(':'));
            if (std::find(layout.seams.begin(), layout.seams.end(), name) == layout.seams.end()) layout.seams.push_back(name);
        }
        std::lock_guard<std::mutex> lock(mutex_);
        buttonHits_ = layout.buttons.hits;
        sliderHits_ = layout.slider.hits;
        return layout;
    }

    //@own: a pointer event in body points to every button's ButtonTracker and the slider's SliderTracker; true when the state changed (the frame is then asked for again)
    bool OnPointer(const Platform::PointerEvent& event) {
        std::lock_guard<std::mutex> lock(mutex_);
        const LiquidGlassState before = state_;
        const bool down = event.type == Platform::PointerEvent::Type::Down, up = event.type == Platform::PointerEvent::Type::Up;
        if (event.button != 0 && (down || up)) return false;
        const bool leave = event.type == Platform::PointerEvent::Type::Leave || event.type == Platform::PointerEvent::Type::Cancel;
        using ButtonEvent = Components::ButtonTracker::Event;
        const ButtonEvent buttonEvent = down ? ButtonEvent::Down : up ? ButtonEvent::Up : leave ? ButtonEvent::Leave : ButtonEvent::Move;
        for (const Components::GlassButtonHit& hit : buttonHits_) {
            if (hit.index >= kLiquidGlassButtonCount) continue;
            const Point local{event.position.x - hit.frame.x, event.position.y - hit.frame.y};
            buttonTrackers_[hit.index].Handle(buttonEvent, local, hit.shape, {hit.frame.width, hit.frame.height}, hit.controlSize);
            state_.buttons[hit.index] = buttonTrackers_[hit.index].State();
        }
        using SliderEvent = Components::SliderTracker::Event;
        const SliderEvent sliderEvent = down ? SliderEvent::Down : up ? SliderEvent::Up : leave ? SliderEvent::Leave : SliderEvent::Move;
        for (const Components::SliderHit& hit : sliderHits_) {
            const Point local{event.position.x - hit.frame.x, event.position.y - hit.frame.y};
            const std::optional<double> value =
                sliderTracker_.Handle(sliderEvent, local, {hit.frame.width, hit.frame.height}, hit.knobLength, state_.amount);
            // DesignLibrarySlider's onChange(of: value) while editing: an arrival at an end bounces that end's label (LabeledSlider's
            // symbolEffect(.bounce, value:) on each counter).
            if (value && *value != state_.amount && sliderTracker_.State() == Components::InteractionState::Pressed) {
                if (*value == 0.0) bounces_[0].Start(now_);
                if (*value == 1.0) bounces_[1].Start(now_);
            }
            if (value) state_.amount = *value;
            state_.slider = sliderTracker_.State();
        }
        return before.buttons != state_.buttons || before.slider != state_.slider || before.amount != state_.amount;
    }

    //@own: a scroll event over the card to its ScrollPhysics: a touchpad's pan carries its phases (the fingers down, moving 1:1, lifted, and the momentum after), a precise wheel turn without a phase may stretch past an end and snaps back after a quiet moment, any other glides by lines; true when what is drawn changed or is on its way. An event outside the card, where the last layout put it, goes to nothing here (a pan keeps the card it began over)
    bool OnScroll(const Platform::ScrollEvent& event, double now) {
        std::lock_guard<std::mutex> lock(mutex_);
        const Rect& card = cardFrame_;
        const bool inside = card.width > 0.0 && event.position.x >= card.x && event.position.x < card.x + card.width && event.position.y >= card.y &&
                            event.position.y < card.y + card.height;
        using Phase = Platform::ScrollPhase;
        if (event.phase == Phase::Began) panOverCard_ = inside;
        if (event.phase != Phase::None ? !panOverCard_ : !inside) return false;
        const double before = scroll_.Position().y - peek_.Offset();
        const double alphaBefore = fadeAlpha_;
        if (event.phase == Phase::None || event.phase == Phase::Began || event.phase == Phase::Changed) peek_.Cancel(now); // a scroll phase but idle (GlassStylePreviewView)
        scroll_.OnScroll(event, now);
        if (event.phase == Phase::Ended || event.phase == Phase::Cancelled) panOverCard_ = false;
        fadeAlpha_ = scroll_.Fade().Alpha(now);
        return scroll_.Position().y - peek_.Offset() != before || fadeAlpha_ != alphaBefore || scroll_.Gliding();
    }

    //@own: the host's clock reaches `now`: the opening peek, a momentum, a stretch held and snapping back, and the knob's fade run on; true when what is drawn changed
    bool Advance(double now) {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool bounced = bounces_[0].Animating(now_) || bounces_[1].Animating(now_);
        now_ = now;
        const double before = scroll_.Position().y - peek_.Offset();
        const double alphaBefore = fadeAlpha_;
        if (peekEnabled_) {
            peek_.Start(now);
            peek_.Advance(now);
        }
        scroll_.Step(now, pointsPerPixel_);
        fadeAlpha_ = scroll_.Fade().Alpha(now);
        return scroll_.Position().y - peek_.Offset() != before || fadeAlpha_ != alphaBefore || bounced;
    }

    //@own: whether the peek, a momentum, a stretch or the knob's fade is running, so the frames go on
    bool Animating() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return MovingNow() || scroll_.Fade().Animating(now_) || (peekEnabled_ && peek_.Animating());
    }

    //@own: whether the next frame differs from this one; a peek between its steps and a knob before it fades do not, NextStep is when they do
    bool Moving() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return MovingNow();
    }

    //@own: the seconds from the last Advance to the peek's next step or the knob's fade, the sooner
    std::optional<double> NextStep() const {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::optional<double> step = peekEnabled_ ? peek_.NextStep() : std::nullopt;
        const std::optional<double> hide = scroll_.Fade().HideIn(now_);
        if (!step) return hide;
        const double peek = std::max(0.0, *step - now_);
        return hide ? std::min(peek, *hide) : peek;
    }

    //@own: the opening peek on or off (the host's live window turns it on; a dump, a check or a test leaves it off)
    void SetPeek(bool enabled) {
        std::lock_guard<std::mutex> lock(mutex_);
        peekEnabled_ = enabled;
    }

    //@own: the opening peek run to `seconds` on its own clock and held there (a dump of its peak)
    void SetPeekAt(double seconds) {
        std::lock_guard<std::mutex> lock(mutex_);
        peek_.RunTo(seconds);
    }

    //@own: the content's offset set directly, held to the content at the next layout (a dump, a check, a test)
    void SetScroll(double offset) {
        std::lock_guard<std::mutex> lock(mutex_);
        scrollRequest_ = offset;
    }

    //@own: the card's frame as the last layout placed it, for a scripted wheel (the perf run); empty before the first layout
    std::optional<Rect> CardFrame() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cardFrame_.width <= 0.0) return std::nullopt;
        return cardFrame_;
    }

    //@own: the content's offset held to the content, as the last layout left it
    double ScrollOffset() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return scroll_.Offset();
    }

    //@own: the toolbar buttons' hits the last layout kept, for a scripted pointer (the perf run)
    std::vector<Components::GlassButtonHit> ButtonHits() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return buttonHits_;
    }

    //@own: the slider's hits the last layout kept, for a scripted pointer (the perf run)
    std::vector<Components::SliderHit> SliderHits() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return sliderHits_;
    }

    //@own: the state as the pointer left it
    LiquidGlassState State() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return state_;
    }

    //@own: the slider's value set from outside (the preference another program wrote), unless the pointer holds its knob
    void SetAmount(double amount) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_.slider != Components::InteractionState::Pressed) state_.amount = amount;
    }

    //@own: a string of the framework's table for the user's languages, the key itself without the table (PrepareFiles loads it)
    std::string Text(const std::string& key) const { return assets_.Text(key); }

    //@own: where the screen starts in its body and whether it draws its heading and subtitle (the demo: 60 down, both drawn)
    void SetPlacement(LiquidGlassPlacement placement) { placement_ = placement; }

    //@own: the photographs decoded on a thread of their own, for PrepareFiles to take: a window's first frame need not wait for all of it
    void Preload(const std::filesystem::path& appleDir) {
        if (!filesReady_ && !loading_.valid() && !assets_.Any())
            loading_ = std::async(std::launch::async, [appleDir] { return AppearancePreviewAssets::Load(appleDir); });
    }

    //@own: what Prepare reads from disk and needs no GPU for, made once: the label measure, the body font and the photographs under `appleDir`; false and *error when the font cannot be read
    bool PrepareFiles(const std::filesystem::path& appleDir, std::string* error) {
        if (filesReady_) return true;
        const std::filesystem::path font = Glassier::Asset::SystemFont(appleDir);
        symbols_ = appleDir;
        if (!measure_) {
            Timing::Scope timing("prepare.measure");
            std::shared_ptr<const Components::LabelMeasure> measure = Components::MakeSystemLabelMeasure(font, error, symbols_);
            if (!measure) return false;
            measure_ = std::move(measure);
        }
        {
            Timing::Scope timing("prepare.font");
            face_ = Text::FontFace::Load(font);
        }
        if (!face_ || !Text::ApplyDescription(Text::MakeBodyDescription(), *face_)) {
            if (error != nullptr) *error = "NOT VERIFIED: the font " + font.string() + " cannot be read";
            return false;
        }
        if (!assets_.Any()) {
            Timing::Scope timing("prepare.photos");
            assets_ = loading_.valid() ? loading_.get() : AppearancePreviewAssets::Load(appleDir);
        }
        content_.reset(), toolbar_.reset(); // laid out without the files
        filesReady_ = true;
        return true;
    }

    //@own: what the first frame rasterizes on the CPU at a size, scale and appearance, made into the caches it reads: the photographs and the texts; false and *error when a file is missing
    bool Warm(const std::filesystem::path& appleDir, Size bodyPoints, double scale, Appearance appearance, std::string* error) {
        if (!PrepareFiles(appleDir, error)) return false;
        const LiquidGlassLayout layout = Layout(bodyPoints, appearance, scale);
        for (const LiquidGlassImage& image : layout.images) Prepared(image, scale);
        for (const LiquidGlassText& line : layout.texts)
            labels_.Line(*face_, line.text, line.pointSize, Components::HierarchicalColor(line.level, appearance), scale);
        return true;
    }

    //@own: what the screen draws on a tree made on first use over its context: the files PrepareFiles reads, then the components' layers
    bool PrepareLayers(Render::Context& context, const std::filesystem::path& appleDir, std::string* error) {
        if (tree_) return true;
        if (!PrepareFiles(appleDir, error)) return false;
        const std::filesystem::path font = Glassier::Asset::SystemFont(appleDir);
        auto tree = std::make_unique<TreeParts>();
        tree->context = &context;
        tree->buttons = Components::GlassButtonLayers::Create(context, font, error, symbols_);
        tree->field = Components::SearchFieldLayers::Create(context, font, error, symbols_);
        if (!tree->buttons || !tree->field) return false;
        tree->card.SetMasksToBounds(true);
        tree->card.AddSublayer(&tree->scrolled);
        tree_ = std::move(tree);
        return true;
    }

    //@own: what PrepareLayers made, given back before the tree's context goes
    void ReleaseLayers() { tree_.reset(); }

    // The card is a layer with masksToBounds and the corner radius (circular corners: seam of its continuous ones); its
    // photographs and texts are contents under one scrolled layer, so a scroll moves that layer alone and uploads nothing.
    //@own: the screen as layers under `parent`, bottom first
    void UpdateLayers(Render::LayerContext& layers, Render::Layer& parent, Size bodyPoints, double scale, Appearance appearance) {
        TreeParts& t = *tree_;
        const LiquidGlassLayout layout = Layout(bodyPoints, appearance, scale);
        std::vector<Render::Layer*> order, inside;
        std::size_t used = 0;
        const auto contents = [&](const std::string& key, const Image& image, int x, int y) -> Render::Layer* {
            auto& slot = t.parts[key];
            if (!slot) slot = std::make_unique<Components::ContentsLayer>(*t.context);
            slot->Show(key, image, x, y, scale);
            ++used;
            return &slot->Root();
        };
        const std::string suffix = "|" + std::to_string(scale) + (appearance == Appearance::Dark ? "|d" : "|l");
        std::size_t index = 0;
        const auto text = [&](const LiquidGlassText& line, double ox, double oy) -> Render::Layer* {
            const Components::LabelTextRaster* raster =
                labels_.Line(*face_, line.text, line.pointSize, Components::HierarchicalColor(line.level, appearance), scale);
            if (raster == nullptr) throw std::runtime_error("a text cannot be rasterized");
            if (raster->layer.image.width <= 0 || raster->layer.image.height <= 0) return nullptr;
            return contents("t" + std::to_string(index++) + line.text + "|" + std::to_string(line.pointSize) + "|" + std::to_string(static_cast<int>(line.level)) + suffix,
                            raster->layer.image,
                            static_cast<int>(std::lround((line.frame.x - ox) * scale)) - static_cast<int>(std::lround(raster->origin.x)),
                            static_cast<int>(std::lround((line.frame.y - oy + raster->ascent) * scale)) - static_cast<int>(std::lround(raster->origin.y)));
        };
        const auto symbol = [&](const LiquidGlassEndSymbol& s) -> Render::Layer* {
            const Components::LabelSymbolRaster* raster =
                labels_.Glyph(symbols_, s.name, Symbol::MediumRegularScalars, kLiquidGlassBodySize, scale,
                              Components::HierarchicalColor(Components::HierarchicalLevel::Secondary, appearance));
            if (raster == nullptr) return nullptr;
            Render::Layer* const layer = contents("s" + s.name + suffix, raster->layer.image,
                                                  static_cast<int>(std::lround((s.frame.x + (s.frame.width - raster->content.width) / 2.0) * scale)) + raster->layer.x,
                                                  static_cast<int>(std::lround((s.frame.y + (s.frame.height - raster->content.height) / 2.0) * scale)) + raster->layer.y);
            if (layer != nullptr && layer->Fields().transform[0] != s.scale)
                layer->SetTransform({s.scale, 0.0, 0.0, 0.0, 0.0, s.scale, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0});
            return layer;
        };
        const auto put = [](std::vector<Render::Layer*>& list, Render::Layer* layer) {
            if (layer != nullptr) list.push_back(layer);
        };
        for (const LiquidGlassText& line : layout.texts)
            if (!line.inCard) put(order, text(line, 0.0, 0.0));
        // The card: what it scrolls is placed at offset 0 and moved whole by the offset.
        // The card and the offset stand on whole pixels (PixelSnapping): the photographs and the texts stay sharp.
        const auto snapped = [scale](double v) { return static_cast<double>(std::lround(v * scale)) / scale; };
        const double offset = snapped(layout.scrollOffset);
        Components::SetLayerFrame(t.card, {snapped(layout.card.x), snapped(layout.card.y), snapped(layout.card.width), snapped(layout.card.height)});
        if (t.card.Fields().cornerRadius != layout.cardCorner) t.card.SetCornerRadius(layout.cardCorner);
        Components::SetLayerFrame(t.scrolled, {0.0, -offset, snapped(layout.card.width), snapped(std::max(layout.contentHeight, layout.card.height))});
        const double ox = layout.card.x, oy = layout.card.y - layout.scrollOffset;
        for (const LiquidGlassImage& image : layout.images) {
            const PreparedPhoto& photo = Prepared(image, scale);
            put(inside, contents("p" + image.name + suffix + std::to_string(photo.width) + "x" + std::to_string(photo.height), photo.pixels,
                                 static_cast<int>(std::lround((image.frame.x - ox) * scale)), static_cast<int>(std::lround((image.frame.y - oy) * scale))));
        }
        for (const LiquidGlassText& line : layout.texts)
            if (line.inCard) put(inside, text(line, ox, oy));
        Components::ArrangeSublayers(t.scrolled, inside);
        order.push_back(&t.card);
        if (layout.indicator.visible && layout.indicatorAlpha > 0.0) {
            Components::SetLayerFrame(t.indicator, layout.indicatorFrame);
            Components::SetLayerFill(t.indicator, Components::ScrollIndicatorKnobColor(appearance),
                                     layout.indicatorAlpha, layout.indicatorFrame.width / 2.0);
            order.push_back(&t.indicator);
        }
        t.buttons->Update(layers, layout.buttons, bodyPoints, scale);
        t.field->Update(layers, layout.field, bodyPoints, scale);
        order.push_back(&t.buttons->Root());
        order.push_back(&t.field->Root());
        if (!layout.field.frames.empty()) put(order, text(layout.searchText, 0.0, 0.0)), put(order, symbol(layout.searchSymbol));
        t.slider.Update(layers, layout.slider, bodyPoints, scale);
        order.push_back(&t.slider.Root());
        for (const LiquidGlassEndSymbol& s : layout.endSymbols) put(order, symbol(s));
        Components::ArrangeSublayers(parent, order);
        // The contents of another scale or appearance go once none of this frame's layers is theirs.
        if (t.parts.size() > 2 * used + 16)
            std::erase_if(t.parts, [](const auto& part) { return part.second->Root().Superlayer() == nullptr; });
    }

    //@own: how many contents the screen's layers uploaded so far (a scroll uploads none)
    int LayerUploads() const {
        int n = 0;
        if (tree_) {
            for (const auto& [key, part] : tree_->parts) n += part->Uploads();
            n += tree_->buttons->Uploads() + tree_->field->Uploads();
        }
        return n;
    }

private:

    // The card's content as it stands unscrolled, its frames from the content's top left.
    struct Content {
        double scale = 0.0, height = 0.0;
        std::vector<LiquidGlassText> texts;
        std::vector<LiquidGlassImage> images;
        std::vector<std::string> seams;
    };

    // The toolbar laid out, and what it was laid out for.
    struct ToolbarLayout {
        decltype(LiquidGlassState::buttons) states{};
        double amount = 0.0, scale = 0.0;
        Appearance appearance = Appearance::Light;
        Point origin;
        Runtime::DrawList list;
        Components::GlassButtonScene buttons;
        Components::SearchFieldScene field;
        LiquidGlassEndSymbol searchSymbol;
        LiquidGlassText searchText;

        //@own: whether it is the toolbar of these
        bool For(const LiquidGlassState& state, Appearance look, double pixels, Point at) const {
            return states == state.buttons && amount == state.amount && appearance == look && scale == pixels && origin.x == at.x && origin.y == at.y;
        }
    };

    //@own: a broken paragraph as a stack of its lines, each `like` with its text added to `texts` and placed under the paragraph's id and its number
    static Runtime::Element Lines(const std::string& id, const Components::ParagraphLayout& laid, const LiquidGlassText& like, std::vector<LiquidGlassText>& texts) {
        std::vector<Runtime::Element> lines;
        for (const Components::ParagraphLine& line : laid.lines) {
            LiquidGlassText& text = texts.emplace_back(like);
            text.text = line.text, text.place = id + "." + std::to_string(lines.size());
            lines.push_back(Runtime::Place(text.place, line.size.width, line.size.height));
        }
        return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, std::move(lines));
    }

    //@own: the card's content as its view describes it, the hero over the text block, laid out at the card's width, its paragraphs broken by `paragraph`
    Content ContentAt(double scale, const auto& paragraph) const {
        using Role = LiquidGlassText::Role;
        using Level = Components::HierarchicalLevel;
        Content content;
        content.scale = scale;
        const double textWidth = kLiquidGlassCardWidth - 2.0 * kLiquidGlassTextPadding;
        const auto text = [&](const std::string& id, Role role, const char* string, double size, Level level) {
            return Lines(id, paragraph(assets_.Text(string), size, textWidth, content.seams), {role, {}, {}, size, level, true}, content.texts);
        };
        std::vector<Runtime::Element> block;
        block.push_back(text("title", Role::CardTitle, kLiquidGlassCardTitle, kLiquidGlassTitleSize, Level::Primary).Padding(Runtime::EdgeSet::Bottom, -4.0));
        block.push_back(text("subtitle", Role::CardSubtitle, kLiquidGlassCardSubtitle, kLiquidGlassTitleSize, Level::Secondary).Padding(Runtime::EdgeSet::Bottom, 4.0));
        block.push_back(text("description", Role::CardDescription, kLiquidGlassCardDescription, kLiquidGlassBodySize, Level::Primary));
        // The hero: Image("apple-park").resizable().frame(width: 268, height: 152) (0x2612e24b4), full width at the content's top.
        content.images.push_back({"apple-park", {}, 0.0});
        for (const LiquidGlassSectionText& section : kLiquidGlassSections) {
            // The section: its photograph padded 16 above and below, then the title, then the text, 8 apart.
            const std::string name = section.image;
            const Image* photo = assets_.Catalog(name);
            const double aspect = photo != nullptr ? static_cast<double>(photo->height) / photo->width : 2.0 / 3.0;
            content.images.push_back({name, {}, kLiquidGlassCardCorner});
            block.push_back(Runtime::Place(name, textWidth, textWidth * aspect).Padding(Runtime::EdgeSet::Top | Runtime::EdgeSet::Bottom, kLiquidGlassSectionImagePadding));
            block.push_back(text(name + ".title", Role::SectionTitle, section.title, kLiquidGlassTitleSize, Level::Primary));
            block.push_back(text(name + ".body", Role::SectionBody, section.body, kLiquidGlassBodySize, Level::Primary));
        }
        const std::map<std::string, Rect> places = Runtime::PlacesOf(
            Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, Runtime::Place("apple-park", kLiquidGlassCardWidth, kLiquidGlassHeroHeight),
                            Runtime::VStack({Runtime::HorizontalAlignment::Leading, kLiquidGlassStackSpacing}, std::move(block)).Padding(kLiquidGlassTextPadding))
                .Id("content"),
            {kLiquidGlassCardWidth, 0.0});
        for (LiquidGlassText& line : content.texts) line.frame = places.at(line.place);
        for (LiquidGlassImage& image : content.images) image.frame = places.at(image.name);
        content.height = places.at("content").height;
        return content;
    }

    //@own: the toolbar through the Runtime, and its search item's label
    ToolbarLayout ToolbarAt(const LiquidGlassState& state, Appearance appearance, double scale, Point origin) const {
        ToolbarLayout made;
        made.states = state.buttons, made.amount = state.amount, made.scale = scale, made.appearance = appearance, made.origin = origin;
        Runtime::Graph graph(ToolbarDescription(state, appearance, scale, measure_));
        graph.Update();
        graph.Layout({kLiquidGlassCardWidth - 2.0 * kLiquidGlassToolbarPadding, kLiquidGlassToolbarHeight});
        made.list = Components::ToolbarPlatters(graph.Draw());
        made.buttons = Components::GlassButtonSceneOf(made.list, origin, scale);
        made.field = Components::SearchFieldSceneOf(made.list, origin, scale);
        // The search item's label: HStack(alignment: .center, spacing: 8) { Image(systemName: "magnifyingglass"), Text("Search") }
        // (0x2612e750c, 0x2612e72d8), both .body, centred in the item's frame (seam ToolbarSearchLabel).
        if (!made.field.frames.empty()) {
            const Rect field = made.field.frames[0];
            std::vector<std::string> labelSeams;
            const Size symbol =
                measure_->MeasureSymbol(kLiquidGlassSearchSymbol, kLiquidGlassBodySize, scale, labelSeams).value_or(Size{16.0, 16.0});
            const std::string label = assets_.Text(kLiquidGlassSearchPlaceholder);
            const Size text = measure_->Measure(label, kLiquidGlassBodySize, scale, labelSeams);
            const std::map<std::string, Rect> places = Runtime::PlacesOf(
                Runtime::HStack({.spacing = kLiquidGlassStackSpacing}, Runtime::Place("symbol", symbol.width, symbol.height), Runtime::Place("text", text.width, text.height))
                    .Frame(field.width, field.height),
                {field.width, field.height});
            const auto at = [&](const char* id) {
                const Rect& r = places.at(id);
                return Rect{field.x + r.x, field.y + r.y, r.width, r.height};
            };
            made.searchSymbol = {kLiquidGlassSearchSymbol, at("symbol")};
            made.searchText = {LiquidGlassText::Role::Heading, label, at("text"), kLiquidGlassBodySize, Components::HierarchicalLevel::Secondary, false};
        }
        return made;
    }

    //@own: the photograph that stands for a catalog image: its own file, else the embedded photograph, else none
    const Image* PhotoFor(const std::string& name) const {
        if (const Image* photo = assets_.Catalog(name)) return photo;
        if (assets_.embedded) return &*assets_.embedded;
        return nullptr;
    }

    // A photograph made once for a frame's size in device pixels: the source averaged down (or sampled up) to the frame, stretched
    // as a resizable image is, with the corners of its clip shape baked in.
    struct PreparedPhoto {
        int width = 0, height = 0;
        double scale = 0.0;
        double corner = 0.0;
        Image pixels;
    };

    //@own: what moves from frame to frame, under the caller's lock; a peek not yet started waits for the frame that starts it
    bool MovingNow() const {
        return scroll_.Moving(now_) || (peekEnabled_ && (!peek_.Started() || peek_.Moving())) || sliderTracker_.Motion()->NeedsFrame() ||
               bounces_[0].Animating(now_) || bounces_[1].Animating(now_);
    }

    //@own: the photograph of `image` at `scale`, made on first use and kept while its size is the same
    const PreparedPhoto& Prepared(const LiquidGlassImage& image, double scale) {
        const int width = std::max(1, static_cast<int>(std::lround(image.frame.width * scale)));
        const int height = std::max(1, static_cast<int>(std::lround(image.frame.height * scale)));
        PreparedPhoto& prepared = prepared_[image.name];
        if (prepared.width == width && prepared.height == height && prepared.scale == scale && prepared.corner == image.corner)
            return prepared;
        prepared.width = width, prepared.height = height, prepared.scale = scale, prepared.corner = image.corner;
        prepared.pixels = Image::Make(width, height);
        const Image* photo = PhotoFor(image.name);
        ParallelBands(height, [&](int py) {
            for (int px = 0; px < width; ++px) {
                const double cover = image.corner > 0.0 ? LiquidGlassDetail::RoundedCoverage(px + 0.5, py + 0.5, 0.0, 0.0, width, height, image.corner * scale) : 1.0;
                if (cover <= 0.0) continue;
                float rgba[4] = {0.5f, 0.5f, 0.5f, 1.0f};
                if (photo != nullptr) LiquidGlassDetail::Average(*photo, px, py, width, height, rgba);
                float* d = prepared.pixels.Pixel(px, py);
                for (int k = 0; k < 4; ++k) d[k] = rgba[k] * static_cast<float>(cover);
            }
        });
        return prepared;
    }

    std::shared_ptr<const Components::LabelMeasure> measure_;
    AppearancePreviewAssets assets_;
    LiquidGlassPlacement placement_;
    mutable std::mutex mutex_;
    LiquidGlassState state_;
    std::array<Components::ButtonTracker, kLiquidGlassButtonCount> buttonTrackers_{};
    Components::SliderTracker sliderTracker_;
    std::vector<Components::GlassButtonHit> buttonHits_;
    std::vector<Components::SliderHit> sliderHits_;
    std::unique_ptr<Text::FontFace> face_;
    std::future<AppearancePreviewAssets> loading_; // Preload's
    bool filesReady_ = false; // PrepareFiles has made the measure, the face and the photographs
    std::filesystem::path symbols_;
    Components::LabelRasterCache labels_;
    std::map<std::string, PreparedPhoto> prepared_;
    std::map<std::tuple<std::string, double, double, double>, std::pair<Components::ParagraphLayout, std::vector<std::string>>> paragraphs_;
    std::optional<Content> content_;       // of the last scale laid out
    std::optional<ToolbarLayout> toolbar_; // of the last state laid out
    // The ScrollView: its position, a direct offset asked for before the next layout, and the card's frame as the last layout placed it.
    Components::ScrollModel scroll_;
    double pointsPerPixel_ = 1.0;   // of the last layout
    Components::ScrollPeek peek_;
    double fadeAlpha_ = 1.0;
    std::array<Components::SymbolBounce, 2> bounces_;   // the slider's minimum and maximum labels
    double now_ = 0.0;                                   // the host's clock at the last Advance
    bool peekEnabled_ = false;
    bool panOverCard_ = false; // a touchpad pan began over the card
    std::optional<double> scrollRequest_;
    Rect cardFrame_;
    // The screen on a tree (PrepareLayers).
    struct TreeParts {
        Render::Context* context = nullptr;
        Render::Layer card, scrolled, indicator;
        std::map<std::string, std::unique_ptr<Components::ContentsLayer>> parts;
        std::unique_ptr<Components::GlassButtonLayers> buttons;
        std::unique_ptr<Components::SearchFieldLayers> field;
        Components::SliderLayers slider;
    };
    std::unique_ptr<TreeParts> tree_;
};

} // namespace Glassier::App
