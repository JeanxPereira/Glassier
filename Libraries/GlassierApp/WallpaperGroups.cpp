#include <GlassierApp/WallpaperGroups.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace Glassier::Components {

namespace {

using namespace Runtime;

// A press released over the leaf picks it (TapGesture(count: 1)).
class Tap final : public InputHandler {
public:
    //@own: a tap's action at a leaf
    explicit Tap(std::function<void()> action) : action_(std::move(action)) {}
    //@own: the release inside the leaf runs the action
    void OnPointer(PointerPhase phase, Point point, Size size, int, KeyModifiers) override {
        if (phase == PointerPhase::Up && point.x >= 0.0 && point.y >= 0.0 && point.x < size.width && point.y < size.height && action_) action_();
    }

private:
    std::function<void()> action_;
};

//@own: a leaf of a fixed size that takes a tap
Element TappedLeaf(const char* kind, Size size, std::shared_ptr<const void> payload, std::function<void()> action) {
    LeafOptions leaf;
    leaf.kind = kind;
    leaf.sizing = [size](const ProposedSize&) { return size; };
    leaf.payload = std::move(payload);
    if (action) leaf.input = std::make_shared<Tap>(std::move(action));
    return Leaf(std::move(leaf));
}

inline constexpr const char* kAddPhotoGlyph = "WallpaperAddPhotoGlyph";

// AddPhotoButton's label (0x1000720ac, its stack 0x100071ef8): VStack(.center, spacing 5) { Image(systemName: "photo.badge.plus") at 26, tertiary; Text("ADD_PHOTO") .caption,
// secondary, one line }.padding(5) in a frame of 107.5 x 71 over a rounded rectangle of 4, continuous, in quinary (0x10006dfc0).
struct AddPhotoLabel {
    WallpaperTexts texts;
    std::function<void()> chosen;
    //@re D WallpaperApp sub_1000720AC
    Element body() const {
        std::vector<std::string> seams;
        const std::shared_ptr<const LabelMeasure> measure = Env<LabelMeasureKey>();
        const double scale = Env<DisplayScaleKey>();
        const Size glyph = measure ? measure->MeasureSymbol("photo.badge.plus"_symbol, 26.0, scale, seams).value_or(Size{}) : Size{};
        LeafOptions symbol;
        symbol.kind = kAddPhotoGlyph;
        symbol.sizing = [glyph](const ProposedSize&) { return glyph; };
        Element label = VStack({HorizontalAlignment::Center, WallpaperAddPhotoSpacing}, Leaf(std::move(symbol)),
                               Text(texts.addPhoto, texts.captionSize, HierarchicalLevel::Secondary))
                            .Padding(WallpaperAddPhotoSpacing);
        auto tile = std::make_shared<WallpaperItem>();
        tile->id = WallpaperAddPhotoId, tile->kind = WallpaperThumbnailKind::AddPhoto;
        return ZStack(Alignment::Center(), {TappedLeaf(WallpaperThumbnailLeaf, {WallpaperTileWidth, WallpaperTileHeight}, tile, chosen), std::move(label)});
    }
};

// GroupItemView (0x100038074): the thumbnail at 107.5 x 71 (a colour's at 48.75), its caption under it in .caption, two lines kept,
// as wide as 107.5 at the most, unless the group hides its labels.
//@re D WallpaperApp sub_100038074
Element ItemView(const WallpaperGroup& group, const WallpaperItem& item, const WallpaperTexts& texts, const WallpaperActions& actions) {
    if (item.kind == WallpaperThumbnailKind::AddPhoto)
        return AddPhotoLabel{texts, [chosen = actions.chosen] {
                                 if (chosen) chosen(WallpaperAddPhotoId);
                             }};
    const bool swatch = item.kind == WallpaperThumbnailKind::SolidColor;
    const Size size = swatch ? Size{WallpaperSwatch, WallpaperSwatch} : Size{WallpaperTileWidth, WallpaperTileHeight};
    Element thumbnail = TappedLeaf(WallpaperThumbnailLeaf, size, std::make_shared<WallpaperItem>(item), [chosen = actions.chosen, id = item.id] {
        if (chosen) chosen(id);
    });
    if (group.labelsHidden || item.name.empty() || swatch) return thumbnail;
    // .lineLimit(2, reservesSpace: true): the caption's box two lines tall, the text on its first.
    FlexFrameOptions wide;
    wide.maxWidth = WallpaperTileWidth, wide.alignment = Alignment::Top();
    Element caption = Text(item.name, texts.captionSize).Frame(wide);
    return VStack({HorizontalAlignment::Center, WallpaperItemCaptionSpacing}, std::move(thumbnail),
                  std::move(caption).Frame(std::nullopt, 2.0 * texts.captionLine, Alignment::Top()));
}

// ShowHideButton (0x1000873b0): "Show All (n)" or "Show Less" in .subheadline, secondary (ShowHideButtonStyle 0x10008707c).
//@re D WallpaperApp sub_1000873B0
Element ShowHideButton(const WallpaperGroup& group, bool expanded, const WallpaperTexts& texts, const WallpaperActions& actions) {
    std::string label = texts.showLess;
    if (!expanded) {
        label = texts.showAll;
        if (const std::size_t at = label.find("%@"); at != std::string::npos) label.replace(at, 2, std::to_string(group.items.size()));
    }
    LeafOptions hit;
    hit.sizing = [](const ProposedSize& proposed) { return Size{proposed.width.value_or(0.0), proposed.height.value_or(0.0)}; };
    hit.input = std::make_shared<Tap>([toggled = actions.toggled, id = group.id] {
        if (toggled) toggled(id);
    });
    return Text(std::move(label), texts.subheadlineSize, HierarchicalLevel::Secondary).Overlay(Leaf(std::move(hit)));
}

// GroupHeaderView (0x100034c54): HStack(.firstTextBaseline, spacing 4) { the name, medium; Spacer(); ShowHideButton when the group has
// 5 items or more }. The groups Glassier has set no system image, so the Label is its title alone.
//@re D WallpaperApp sub_100034C54
Element HeaderView(const WallpaperGroup& group, bool expanded, const WallpaperTexts& texts, const WallpaperActions& actions) {
    std::vector<Element> children;
    children.push_back(MediumText(group.name, texts.bodySize));
    children.push_back(Spacer());
    if (group.items.size() >= WallpaperShowAllCount) children.push_back(ShowHideButton(group, expanded, texts, actions));
    return HStack({VerticalAlignment::FirstTextBaseline, WallpaperHeaderSpacing}, std::move(children));
}

// GroupView (0x100040cc8): collapsed, one row in a horizontal scroll view that runs 20 past each side of the column, its content
// margins 20; shown all, a LazyVGrid in its place: "colors" in 8 columns of 48.75, the others in 4 of 107.5, 10 apart both ways.
// Both .padding(.top, 10), and .padding(.bottom, 10) when the labels are hidden.
//@re D WallpaperApp sub_100040CC8
Element GroupView(const WallpaperGroup& group, bool expanded, const WallpaperTexts& texts, const WallpaperActions& actions) {
    std::vector<Element> items;
    for (const WallpaperItem& item : group.items) items.push_back(ItemView(group, item, texts, actions));
    Element content = [&]() -> Element {
        if (!expanded) {
            ScrollContainerOptions scroll;
            scroll.horizontal = true, scroll.vertical = false;
            if (actions.shelves) {
                std::shared_ptr<ScrollModel>& model = (*actions.shelves)[group.id];
                if (!model) model = std::make_shared<ScrollModel>();
                scroll.model = model;
            }
            scroll.margins = EdgeInsets{0.0, WallpaperContentMargin, 0.0, WallpaperContentMargin};
            return Element(ScrollContainer{std::move(scroll), HStack({VerticalAlignment::Center, WallpaperItemSpacing}, std::move(items)).Padding(EdgeSet::Top, WallpaperItemSpacing)})
                .Padding(EdgeInsets{0.0, -WallpaperContentMargin, 0.0, -WallpaperContentMargin});
        }
        const bool colors = group.id == "colors";
        GridItem column = GridItem::Fixed(colors ? WallpaperSwatch : WallpaperTileWidth);
        column.spacing = WallpaperItemSpacing;
        LazyVGridOptions grid;
        grid.columns.assign(colors ? 8 : 4, column);
        grid.alignment = HorizontalAlignment::Leading, grid.spacing = WallpaperItemSpacing;
        return LazyVGrid(std::move(grid), {GridSection{std::nullopt, std::move(items)}}).Padding(EdgeSet::Top, WallpaperItemSpacing);
    }();
    if (group.labelsHidden) content = std::move(content).Padding(EdgeSet::Bottom, WallpaperItemSpacing);
    return VStack({HorizontalAlignment::Center, WallpaperGroupStackSpacing}, HeaderView(group, expanded, texts, actions), std::move(content));
}

// The ring a selected thumbnail wears: strokeBorder(black in dark, white in light, 1.5) padded 1, then strokeBorder(the selection
// style, 2); an image not selected a hairline of 1 in the opposite at 0.08 (0x10008ead8, 0x10008e4d8).
//@re D WallpaperApp sub_10008EAD8
void AppendRing(const Rect& frame, double corner, bool selected, bool circle, Appearance appearance, std::vector<ControlOverlay>& parts) {
    const bool dark = appearance == Appearance::Dark;
    const auto ring = [&](const Rect& r, Color color, double opacity, double width) {
        ControlOverlay part;
        part.frame = r, part.color = color, part.opacity = opacity, part.ring = width;
        part.cornerRadius = circle ? r.width * 0.5 : corner, part.continuous = !circle;
        parts.push_back(part);
    };
    if (selected) {
        const float contrast = dark ? 0.0f : 1.0f;
        ring({frame.x + 1.0, frame.y + 1.0, frame.width - 2.0, frame.height - 2.0}, {contrast, contrast, contrast, 1.0f}, 1.0, 1.5);
        // SelectionShapeStyle: the selected content's accent.
        ring(frame, AccentColor(appearance), 1.0, 2.0);
    } else if (!circle) {
        const float opposite = dark ? 1.0f : 0.0f;
        ring(frame, {opposite, opposite, opposite, 1.0f}, 0.08, 1.0);
    }
}

} // namespace

// The comparator (sub_1001187C8, sorted by sub_10011726C): each group's SortID looked up in a literal dictionary (dynamic 0, yourPhotos 1,
// aerials 2, systemPictures 3, colors 4, albums 5, other 6), a missing one Int.max; ties by sortOrder ascending, then the names by
// localizedStandardCompare. Seam LocalizedStandardCompare: the names compared case-insensitively by code point, not by ICU's collation.
//@re D WallpaperAgent sub_1001187C8
void SortWallpaperGroups(std::vector<WallpaperGroup>& groups) {
    const auto rank = [](WallpaperSortID id) { return id == WallpaperSortID::SystemOther ? std::numeric_limits<int>::max() : static_cast<int>(id); };
    const auto folded = [](const std::string& text) {
        std::string out = text;
        for (char& c : out) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        return out;
    };
    std::stable_sort(groups.begin(), groups.end(), [&](const WallpaperGroup& a, const WallpaperGroup& b) {
        if (rank(a.sortID) != rank(b.sortID)) return rank(a.sortID) < rank(b.sortID);
        if (a.sortOrder != b.sortOrder) return a.sortOrder < b.sortOrder;
        return folded(a.name) < folded(b.name);
    });
}

//@re D WallpaperApp sub_10003E988
Element WallpaperGroupList(std::vector<WallpaperGroup> groups, std::string expanded, WallpaperTexts texts, WallpaperActions actions) {
    std::vector<Element> views;
    for (const WallpaperGroup& group : groups) views.push_back(GroupView(group, group.id == expanded, texts, actions).Id(group.id));
    return VStack({HorizontalAlignment::Center, WallpaperSectionSpacing}, std::move(views));
}

//@re D WallpaperApp sub_1000843D0
Element WallpaperPreview(WallpaperItem shown) {
    return TappedLeaf(WallpaperPreviewLeaf, {WallpaperPreviewWidth, WallpaperPreviewHeight}, std::make_shared<WallpaperItem>(std::move(shown)), {});
}

// ThumbnailView (0x10008d748): an image stretched to its frame and cut by the rounded rectangle of 4, a colour a disc, the add-photo
// tile (AddPhotoButton 0x10006d63c) a rounded rectangle of 4 in quinary under its glyph, photo.badge.plus at 26 in tertiary; the preview the same picture at 160 x 100 cut at 6.
//@re D WallpaperApp sub_10008D748
void AppendWallpaperParts(const Runtime::DrawList& list, Point origin, Appearance appearance, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& draw : list) {
        // What its row shows of it.
        std::optional<Rect> clip;
        if (draw.clip) clip = Rect{origin.x + draw.clip->frame.x, origin.y + draw.clip->frame.y, draw.clip->frame.width, draw.clip->frame.height};
        const std::size_t first = parts.size();
        const auto cut = [&] {
            for (std::size_t i = first; i < parts.size(); ++i) parts[i].clip = clip;
        };
        if (draw.kind == kAddPhotoGlyph) {
            ControlOverlay symbol;
            symbol.frame = {origin.x + draw.frame.x, origin.y + draw.frame.y, draw.frame.width, draw.frame.height};
            symbol.symbol = "photo.badge.plus"_symbol, symbol.pointSize = 26.0;
            symbol.color = HierarchicalColor(HierarchicalLevel::Tertiary, appearance);
            parts.push_back(symbol);
            cut();
            continue;
        }
        const bool preview = draw.kind == WallpaperPreviewLeaf;
        if ((!preview && draw.kind != WallpaperThumbnailLeaf) || draw.payload == nullptr) continue;
        const WallpaperItem& item = *static_cast<const WallpaperItem*>(draw.payload.get());
        const Rect frame{origin.x + draw.frame.x, origin.y + draw.frame.y, draw.frame.width, draw.frame.height};
        const double corner = preview ? WallpaperPreviewCorner : WallpaperTileCorner;
        switch (item.kind) {
        case WallpaperThumbnailKind::Image: {
            ControlOverlay picture;
            picture.frame = frame, picture.cornerRadius = corner, picture.continuous = true;
            picture.picture = item.image, picture.pictureKey = item.imageKey;
            if (picture.picture) parts.push_back(std::move(picture));
            if (!preview) AppendRing(frame, corner, item.selected, false, appearance, parts);
            break;
        }
        case WallpaperThumbnailKind::SolidColor: {
            ControlOverlay fill;
            fill.frame = frame, fill.color = item.color;
            fill.cornerRadius = preview ? corner : frame.width * 0.5, fill.continuous = preview;
            parts.push_back(fill);
            if (!preview) AppendRing(frame, corner, item.selected, true, appearance, parts);
            break;
        }
        case WallpaperThumbnailKind::AddPhoto: {
            ControlOverlay fill;
            fill.frame = frame, fill.cornerRadius = corner, fill.continuous = true;
            fill.color = HierarchicalColor(HierarchicalLevel::Quinary, appearance);
            parts.push_back(fill);
            break;
        }
        }
        cut();
    }
}

} // namespace Glassier::Components
