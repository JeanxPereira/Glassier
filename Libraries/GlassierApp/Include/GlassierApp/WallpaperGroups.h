#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The Wallpaper pane's groups as WallpaperSettingsUICore draws them on macOS 27.2.1 (26B131): each group a header (its name, then "Show
// All (n)" when it has 5 items or more) over a row of thumbnails that runs past the column, or, shown all, a grid in its place; the
// thumbnails 107.5 x 71 with radius 4 continuous, the colours 48.75 discs, the selected one ringed. Notes: Settings\WallpaperPane26B131.md.
namespace Glassier::Components {

inline constexpr double WallpaperTileWidth = 107.5, WallpaperTileHeight = 71.0, WallpaperTileCorner = 4.0;
inline constexpr double WallpaperSwatch = 48.75;
inline constexpr double WallpaperItemSpacing = 10.0, WallpaperSectionSpacing = 20.0, WallpaperHeaderSpacing = 4.0, WallpaperContentMargin = 20.0;
inline constexpr double WallpaperPreviewWidth = 160.0, WallpaperPreviewHeight = 100.0, WallpaperPreviewCorner = 6.0;
// GroupItemView's VStack(.center) of a thumbnail and its caption leaves its spacing to SwiftUI (nil); GroupView's VStack(.center) of the
// header and the row is 0 apart; AddPhotoButton's label is a VStack(.center, spacing 5) padded 5 (0x100071ef8).
inline constexpr std::optional<double> WallpaperItemCaptionSpacing = std::nullopt;
inline constexpr double WallpaperGroupStackSpacing = 0.0;   // GroupView's VStack (0x100040c78)
inline constexpr double WallpaperAddPhotoSpacing = 5.0;
// A group shows "Show All (n)" from this many items (GroupHeaderView, 0x100034e20).
inline constexpr std::size_t WallpaperShowAllCount = 5;

enum class WallpaperThumbnailKind : std::uint8_t { Image, SolidColor, AddPhoto };

// One item of a group, as WallpaperThumbnail and the item's name give it.
struct WallpaperItem {
    std::string id;
    std::string name;                            // the caption, drawn when the group shows labels
    WallpaperThumbnailKind kind = WallpaperThumbnailKind::Image;
    std::shared_ptr<const Image> image;          // .image: the picture (stretched to the tile, as ThumbnailImageView draws it)
    std::string imageKey;
    Color color;                                 // .solidColor
    bool selected = false;
};

// The kind a provider files a group under (WallpaperTypes' SortID, "com.apple.wallpaper.<kind>"), the first key of the groups' order.
enum class WallpaperSortID : std::uint8_t { Dynamic, YourPhotos, Aerials, SystemPictures, Colors, Albums, Other, SystemOther };

struct WallpaperGroup {
    std::string id;                              // "colors" lays its grid out in 8 columns of 48.75
    std::string name;
    WallpaperSortID sortID = WallpaperSortID::Other;
    int sortOrder = 0;
    bool labelsHidden = false;                   // itemLabelsHidden
    std::vector<WallpaperItem> items;
};

// The texts of the pane: the strings of Wallpaper.appex's table, the sizes of the text styles they are drawn in.
struct WallpaperTexts {
    std::string showAll = "Show All (%@)";
    std::string showLess = "Show Less";
    std::string addPhoto = "Add Photo\xE2\x80\xA6";
    // kTypeHierarchySpecMac at the large size (Notes: CoreText\TextStyleSizesMac26B131.md): .caption 10 on a line of 13, .subheadline 11,
    // .body 13, the header's inherited font.
    double captionSize = 10.0, captionLine = 13.0;
    double subheadlineSize = 11.0;
    double bodySize = 13.0;
};

// How far each group's row is scrolled, by the group's id.
using WallpaperShelves = std::map<std::string, std::shared_ptr<ScrollModel>>;

// What the groups tell their owner: an item chosen (by its id; the add-photo tile's is "add_photo"), a group shown all or less.
struct WallpaperActions {
    std::function<void(const std::string& item)> chosen;
    std::function<void(const std::string& group)> toggled;
    std::shared_ptr<WallpaperShelves> shelves = {};   // the owner's, where the rows outlive the view; none: each row's own
};

inline constexpr const char* WallpaperThumbnailLeaf = "WallpaperThumbnail";
inline constexpr const char* WallpaperPreviewLeaf = "WallpaperPreview";
inline constexpr const char* WallpaperAddPhotoId = "add_photo";

// The groups in the order WallpaperAgent gives the pane: by kind (dynamic, your photos, aerials, system pictures, colours, albums, other;
// any other last), then sortOrder, then the name.
void SortWallpaperGroups(std::vector<WallpaperGroup>& groups);
// GroupList: the groups 20 apart, the one whose id is `expanded` as its grid.
Runtime::Element WallpaperGroupList(std::vector<WallpaperGroup> groups, std::string expanded, WallpaperTexts texts, WallpaperActions actions);
// ScreenPreviewView: the shown item at 160 x 100, radius 6 continuous.
Runtime::Element WallpaperPreview(WallpaperItem shown);

// The thumbnails and the preview of a draw list as parts: pictures, fills, rings, the add-photo tile's glyph and text.
void AppendWallpaperParts(const Runtime::DrawList& list, Point origin, Appearance appearance, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
