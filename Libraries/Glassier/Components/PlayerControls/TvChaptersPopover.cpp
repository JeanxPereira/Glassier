#include <Glassier/Components/TvPlayerControls.h>

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ViewTree.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

namespace Glassier::Components {

namespace {

// ChapterMenuRow: the thumbnail's frame (40 x 16 / 9 wide, the label high), the HStack's spacing, the VStack's, the label's height and the row's insets.
constexpr double kThumbWidth = 40.0 * 16.0 / 9.0, kRowSpacing = 8.0, kTextSpacing = 4.0, kLabelHeight = 40.0, kRowInset = 4.0;
// ChaptersPopover: the frame's width between 200 and 320, its height at most 384, 8 about it.
constexpr double kMinWidth = 200.0, kMaxWidth = 320.0, kMaxHeight = 384.0, kPadding = 8.0;
// .subheadline on the Mac (kTypeHierarchySpecMac).
constexpr double kSubheadline = 11.0;
constexpr double kDivider = 1.0;
constexpr double kThumbCorner = 8.0;

double RowPitch() { return kLabelHeight + 2.0 * kRowInset + kDivider; }

// ChapterMenuRow and, but after the last, the divider's row: the label an HStack of the thumbnail's frame and the texts' column, 40 high, as wide as
// the list, its accent under the pointer; the row's insets 4 over and under; the divider from the texts' leading.
struct ChapterRow {
    const TvChapter& chapter;
    bool hovered, divided;
    //@re D _SwiftMedia_SwiftUI sub_2B60625D0
    Runtime::Element body() const {
        using Runtime::Element;
        using Runtime::HStack;
        using Runtime::VStack;
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        const auto nothing = [] { return HStack({}, std::vector<Element>{}); };
        // The image stretched over its frame, cut to continuous corners of 8.
        Element thumbnail = nothing();
        if (chapter.image) {
            ControlOverlay picture;
            picture.cornerRadius = kThumbCorner, picture.continuous = true, picture.picture = chapter.image, picture.pictureKey = chapter.imageKey;
            thumbnail = Shape(ShapeKind::RoundedRectangle, std::move(picture));
        }
        Element accent = nothing();
        if (hovered) {
            ControlOverlay fill;
            fill.color = AccentColor(appearance);
            accent = Shape(ShapeKind::Rectangle, std::move(fill));
        }
        ControlOverlay title, start;
        title.text = chapter.title, title.pointSize = kSubheadline, title.semibold = true;
        start.text = TvChapterTime(chapter.start), start.pointSize = kSubheadline;
        Runtime::FlexFrameOptions wide;
        wide.maxWidth = std::numeric_limits<double>::infinity(), wide.alignment = Runtime::Alignment::Leading();
        std::vector<Element> rows;
        rows.push_back(HStack({.spacing = kRowSpacing}, std::move(thumbnail).Frame(kThumbWidth, kLabelHeight),
                              VStack({Runtime::HorizontalAlignment::Leading, kTextSpacing}, LevelBlock(std::move(title), HierarchicalLevel::Primary, {.limit = 1}),
                                     LevelBlock(std::move(start), HierarchicalLevel::Secondary, {.limit = 1})))
                           .Frame(std::nullopt, kLabelHeight)
                           .Frame(wide)
                           .Background(std::move(accent))
                           .Padding({kRowInset, 0.0, kRowInset, 0.0}));
        if (divided) {
            ControlOverlay line;
            line.color = HierarchicalColor(HierarchicalLevel::Quaternary, appearance);
            rows.push_back(Shape(ShapeKind::Rectangle, std::move(line)).Frame(std::nullopt, kDivider).Padding({0.0, kThumbWidth + kRowSpacing, 0.0, 0.0}));
        }
        return VStack({.spacing = 0.0}, std::move(rows));
    }
};

} // namespace

//@re D _SwiftMedia_SwiftUI sub_2B60168A0
std::string TvChapterTime(double seconds) {
    const unsigned long long whole = static_cast<unsigned long long>(std::max(seconds, 0.0));
    char text[40];
    if (whole >= 3600) std::snprintf(text, sizeof text, "%llu:%02llu:%02llu", whole / 3600, whole % 3600 / 60, whole % 60);
    else std::snprintf(text, sizeof text, "%llu:%02llu", whole / 60, whole % 60);
    return text;
}

// The frame: clamp(L + 79.111, 200, 320) wide, L the widest text column, and min(48 n + (n - 1), 384) high; 8 of padding about it.
//@re D _SwiftMedia_SwiftUI sub_2B608CC5C
TvChaptersLayout LayoutTvChapters(std::span<const TvChapter> chapters, const LabelMeasure& measure, double scale) {
    TvChaptersLayout layout;
    std::vector<std::string> seams;
    for (const TvChapter& chapter : chapters) {
        double title = measure.Measure(chapter.title, kSubheadline, scale, seams).width;
        if (const std::vector<double> carets = measure.SemiboldOffsets(chapter.title, kSubheadline, scale); !carets.empty()) title = std::ceil(carets.back());
        layout.widest = std::max({layout.widest, title, measure.Measure(TvChapterTime(chapter.start), kSubheadline, scale, seams).width});
    }
    const double n = static_cast<double>(chapters.size());
    const double width = std::clamp(layout.widest + kThumbWidth + kRowSpacing, kMinWidth, kMaxWidth);
    layout.rowsHeight = chapters.empty() ? 0.0 : n * (kLabelHeight + 2.0 * kRowInset) + (n - 1.0) * kDivider;
    const double height = std::min(layout.rowsHeight, kMaxHeight);
    layout.list = {kPadding, kPadding, width, height};
    layout.content = {width + 2.0 * kPadding, height + 2.0 * kPadding};
    return layout;
}

//@own: a row's label where it is drawn
Rect TvChapterLabelFrame(const TvChaptersLayout& layout, std::size_t row, Point origin, double scroll) {
    return {origin.x + layout.list.x, origin.y + layout.list.y - scroll + static_cast<double>(row) * RowPitch() + kRowInset, layout.list.width, kLabelHeight};
}

//@own: the row whose label holds the point
int TvChapterAt(const TvChaptersLayout& layout, std::size_t count, Point at, double scroll) {
    if (at.x < layout.list.x || at.x >= layout.list.x + layout.list.width || at.y < layout.list.y || at.y >= layout.list.y + layout.list.height) return -1;
    const double y = at.y - layout.list.y + scroll;
    const int row = static_cast<int>(std::floor(y / RowPitch()));
    if (row < 0 || static_cast<std::size_t>(row) >= count) return -1;
    const double in = y - row * RowPitch();
    return in >= kRowInset && in < kRowInset + kLabelHeight ? row : -1;
}

//@own: the rows that show, each a view where the list has it, cut at the list
std::vector<ControlOverlay> TvChaptersParts(std::span<const TvChapter> chapters, const TvChaptersLayout& layout, Point origin, double scroll, int hovered,
                                            Appearance appearance, const LabelMeasure& measure, double scale) {
    std::vector<ControlOverlay> parts;
    std::vector<ControlGlass> none;
    const Rect list{origin.x + layout.list.x, origin.y + layout.list.y, layout.list.width, layout.list.height};
    HostingEnvironment environment;
    environment.appearance = appearance, environment.displayScale = scale;
    environment.measure = std::shared_ptr<const LabelMeasure>(std::shared_ptr<void>(), &measure);   // the caller's, for this call
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        const double top = list.y - scroll + static_cast<double>(i) * RowPitch();
        if (top + RowPitch() < list.y || top > list.y + list.height) continue;
        const PartsView row(ChapterRow{chapters[i], static_cast<int>(i) == hovered, i + 1 < chapters.size()}, {list.width, RowPitch()}, environment);
        row.Append({list.x, top}, scale, parts, none);
    }
    for (ControlOverlay& part : parts) part.clip = list;
    return parts;
}

} // namespace Glassier::Components
