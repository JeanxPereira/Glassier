#pragma once

#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Metrics.h>

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <tuple>

// The title of the template window (Solarium, style mask 0x800F, no toolbar, leading aligned):
// its rect, baseline and clip as functions of the body size, and the line painted into the body
// layer. Notes: AppKit\TitleBar.md "Title text", CoreText\SystemFontResolution.md (behavior 8 to 13).
namespace Glassier::Window {

//@re D AppKit -[NSThemeFrame _defaultLeadingAlignedTitlebarTitleRect]
inline constexpr double TitleButtonsGap = 4.0;

//@re D AppKit -[NSThemeFrame _defaultLeadingAlignedTitlebarTitleRect]
inline constexpr double TitleTrailingInset = 10.0;

// Rounded to nearest when within this of a whole number, else ceil.
//@re D AppKit -[NSThemeFrame _defaultLeadingAlignedTitlebarTitleRect]
inline constexpr double TitleRoundTolerance = 0.125;

// The text cell draws its string this far inside the field's frame, on each side, for a left-aligned
// (alignment 0) unbordered cell; its measured width is the string's plus twice this.
//@re D AppKit __NSDrawTextCell
inline constexpr double TitleTextInset = 2.0;

// The title cell's width is at least this.
//@re D AppKit -[NSThemeFrame _titleCellSize]
inline constexpr double TitleCellMinWidth = 10.0;

// The sum over the three buttons of width + spacing, plus the leading inset: 78.0.
//@re D AppKit -[NSThemeFrame _minXTitlebarButtonsWidth]
inline constexpr double TitleButtonsWidth =
    3.0 * (TrafficLightSize + TrafficLightSpacing) + TrafficLightLeadingInset;

// The title cell's content style (type 7, background style 12, kCUIBackgroundTypeTitlebarRaised)
// replaces windowFrameTextColor with the colour overlay of the CoreUI effect "Titlebar Raised Text"
// (element 82, part 179): black in Aqua, white in DarkAqua, at these opacities.
//@re D CoreUI -[CUIShapeEffectStack newColorByProcessingColor:]
inline constexpr float TitleColorAlphaLightActive = 0.65f;   // Aqua.car rendition 3883
//@re D CoreUI -[CUIShapeEffectStack newColorByProcessingColor:]
inline constexpr float TitleColorAlphaLightInactive = 0.28f; // Aqua.car rendition 3884
//@re D CoreUI -[CUIShapeEffectStack newColorByProcessingColor:]
inline constexpr float TitleColorAlphaDarkActive = 0.55f;    // DarkAqua.car rendition 3855
//@re D CoreUI -[CUIShapeEffectStack newColorByProcessingColor:]
inline constexpr float TitleColorAlphaDarkInactive = 0.25f;  // DarkAqua.car rendition 3856

// The title cell's text box in points: the typesetter's ascent and descent (whole numbers) and
// their sum, which is the cell height and the title rect's height.
struct TitleCell {
    double ascent{}, descent{}, height{};
};

// The title text rect, its baseline and the right limit of the clip, in body points (top-left
// origin, y down). The rect's width is ceil(min(textWidth, container - 92)), 16.0 high.
struct TitleLayout {
    Rect rect;           // the title text field's frame
    double baseline{};   // from the top of the body
    double clipRight{};  // x of the right edge of the rect
    double textX{};      // x of the pen's start, TitleTextInset inside the rect
};

// ascent = floor(ascender + 0.5), descent = -floor(descender), for a system font of 21 pt or
// less with typesetter behavior 4 and no font leading; height is their sum.
TitleCell MakeTitleCell(const Text::LineMetrics& metrics);

// `textWidth` is the string's advance in points. A utility window's title is centred (_defaultCenteredTitlebarTitleRect), the template's
// leading aligned.
TitleLayout LayoutTitle(Size body, double textWidth, const TitleCell& cell, const TitlebarToolbar& toolbar = {});
// The centred title cell's rect for a cell `cellWidth` wide.
Rect LayoutCenteredTitle(Size body, double cellWidth, const TitleCell& cell, const TitlebarToolbar& toolbar);

// Black or white at the overlay opacity of the appearance and state, straight alpha.
Color TitleColor(Appearance appearance, ActiveState state);

// Shapes and rasterizes titles for a layer of the window. It owns one FreeType face, which
// is mutated by shaping setup and rasterizing: call it from one thread only (the paint thread).
// The rasterized line is kept per (string, scale, appearance, state) and clipped to the body's
// current width by who shows it, so a resize re-clips and never re-rasterizes.
class TitleRenderer {
public:
    // Loads the face file and applies the title description: the palette font for a utility window. Null and *error on failure.
    static std::unique_ptr<TitleRenderer> Create(const std::filesystem::path& font, std::string* error, const TitlebarToolbar& toolbar = {});

    // The title of a body: the rasterized line (kept here, stable until this renderer is destroyed), the
    // device pixel of the body its top-left falls on, and how many of its columns and rows show in a body of `bodyWidthPx` x
    // `bodyHeightPx` (the clip at the title rect's right edge, the body's own edges). `visibleWidth` 0 when none shows.
    struct Line {
        const Image* image = nullptr;
        int x = 0, y = 0;
        int visibleWidth = 0, visibleHeight = 0;
    };
    Line LineOf(int bodyWidthPx, int bodyHeightPx, double scale, const std::string& utf8, Appearance appearance, ActiveState state);

    // The window's width when its title begins at the right (TitlebarToolbar::mirroredIn), 0 else.
    void SetMirrored(double in) { toolbar_.mirroredIn = in; }

    // The layout for a body of `bodyPoints`.
    TitleLayout Layout(Size bodyPoints, const std::string& utf8);

    // The text's advance in points, tracking included.
    double TextWidth(const std::string& utf8);

private:
    TitleRenderer() = default;

    using Key = std::tuple<double, int, int>;  // scale, appearance, state
    struct Entry {
        Text::LineImage line;
        Point drawOrigin;  // where the line's origin sits in the body, device pixels
    };

    struct Placement {
        int offsetX = 0, offsetY = 0, endX = 0;
    };
    Placement PlaceLine(const Entry& entry, int bodyWidthPx, int bodyHeightPx, double scale) const;
    void UseString(const std::string& utf8);
    const Entry& LineFor(double scale, Appearance appearance, ActiveState state);

    std::unique_ptr<Text::FontFace> face_;
    Text::SystemFontDescription description_;
    std::vector<Text::Feature> features_;
    TitleCell cell_;
    TitlebarToolbar toolbar_;   // mirroredIn as SetMirrored told
    std::string string_;
    bool haveString_ = false;
    Text::ShapedLine shaped_;
    double textWidth_ = 0.0;
    std::map<Key, Entry> lines_;
};

} // namespace Glassier::Window
