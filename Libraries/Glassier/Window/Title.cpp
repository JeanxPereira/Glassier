#include <Glassier/Window/Title.h>

#include <Glassier/Runtime/Timing.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Glassier::Window {

//@re D UIFoundation __NSMeasureDefaultLineHeight
TitleCell MakeTitleCell(const Text::LineMetrics& metrics) {
    TitleCell cell;
    cell.ascent = std::floor(metrics.ascent + 0.5);
    cell.descent = -std::floor(-metrics.descent);
    cell.height = cell.ascent + cell.descent;
    return cell;
}

//@re D AppKit -[NSThemeFrame _defaultLeadingAlignedTitlebarTitleRect]
TitleLayout LayoutTitle(Size body, double textWidth, const TitleCell& cell, const TitlebarToolbar& toolbar) {
    const Rect bar = TitleBarRect(body, toolbar);
    // AppKit's y is up: t is the rect's distance above the bar's bottom.
    double t = (bar.height - cell.height) / 2.0;
    const double nearest = std::round(t);
    t = std::fabs(t - nearest) < TitleRoundTolerance ? nearest : std::ceil(t);
    const double buttons = TitlebarButtonsWidth(toolbar);
    TitleLayout layout;
    // The cell's width: the string's typographic width with the inset on both sides (__NSGetTextBoundingRect), at least the minimum.
    const double cellWidth = std::max(textWidth + 2.0 * TitleTextInset, TitleCellMinWidth);
    if (toolbar.utility) {
        layout.rect = LayoutCenteredTitle(body, cellWidth, cell, toolbar);
    } else {
        const double leading = buttons + TitleButtonsGap;
        const double available = body.width - buttons - TitleButtonsGap - TitleTrailingInset;
        layout.rect = {bar.x + leading, bar.y + bar.height - t - cell.height, std::max(0.0, std::ceil(std::min(cellWidth, available))), cell.height};
    }
    if (toolbar.mirroredIn > 0.0) layout.rect.x = body.width - layout.rect.x - layout.rect.width;
    // The baseline is the typesetter's descent above the rect's bottom.
    layout.baseline = layout.rect.y + cell.height - cell.descent;
    layout.clipRight = layout.rect.x + layout.rect.width;
    layout.textX = layout.rect.x + TitleTextInset;
    return layout;
}

// The cell centred in the title bar's container: x = (width - cell) / 2 rounded to nearest within 0.125 of a whole number, else floored, at
// least the max title rect's x (the buttons' width); y centred in the bar as the leading branch has it, with no +1 for a utility window; the
// width ceil(cell), cut at the max title rect's right edge (the bar's width less the buttons' and one button spacing).
//@re D AppKit -[NSThemeFrame _defaultCenteredTitlebarTitleRect]
Rect LayoutCenteredTitle(Size body, double cellWidth, const TitleCell& cell, const TitlebarToolbar& toolbar) {
    const Rect bar = TitleBarRect(body, toolbar);
    const double buttons = TitlebarButtonsWidth(toolbar);
    const double spacing = toolbar.utility ? UtilityTrafficLightSpacing : TrafficLightSpacing;
    const double maxRight = bar.x + bar.width - spacing;
    double x = (body.width - cellWidth) * 0.5;
    const double nearestX = std::round(x);
    x = std::fabs(x - nearestX) < TitleRoundTolerance ? nearestX : std::floor(x);
    x = std::max(x, bar.x + buttons);
    double t = (bar.height - cell.height) * 0.5;
    const double nearestT = std::round(t);
    t = std::fabs(t - nearestT) < TitleRoundTolerance ? nearestT : std::ceil(t);
    if (!toolbar.utility) t += 1.0;
    double width = std::ceil(cellWidth);
    if (x + width > maxRight) width = std::max(0.0, maxRight - x);
    return {x, bar.y + bar.height - t - cell.height, width, cell.height};
}

//@re D AppKit -[NSAppearanceContentStyle _equivalentForegroundColorForColor:textStyleName:contentType:]
Color TitleColor(Appearance appearance, ActiveState state) {
    // The cell's presentation state is 0 (CoreUI 0) while the window has active controls, else 2 (CoreUI 1).
    const bool light = appearance == Appearance::Light;
    const bool active = state == ActiveState::Active;
    const float channel = light ? 0.0f : 1.0f;
    const float alpha = light ? (active ? TitleColorAlphaLightActive : TitleColorAlphaLightInactive)
                              : (active ? TitleColorAlphaDarkActive : TitleColorAlphaDarkInactive);
    return {channel, channel, channel, alpha};
}

//@own: loads the face file and applies the title description (.SFNS-Bold, wght 700, wdth 100, GRAD 400, opsz 17)
std::unique_ptr<TitleRenderer> TitleRenderer::Create(const std::filesystem::path& font, std::string* error, const TitlebarToolbar& toolbar) {
    std::unique_ptr<TitleRenderer> renderer(new TitleRenderer());
    renderer->face_ = Text::FontFace::Load(font);
    if (!renderer->face_) {
        if (error != nullptr) *error = "NOT VERIFIED: the font " + font.string() + " cannot be read; run ExtractApple from the repository root";
        return nullptr;
    }
    renderer->toolbar_ = toolbar;
    renderer->description_ = toolbar.utility ? Text::MakePaletteDescription(*renderer->face_) : Text::MakeTitleDescription();
    if (!Text::ApplyDescription(renderer->description_, *renderer->face_)) {
        if (error != nullptr) *error = "NOT VERIFIED: the font " + font.string() + " lacks an axis of the title description";
        return nullptr;
    }
    //@re D CoreText GetDefaultFeatureList
    renderer->features_ = Text::TitleFeatures();
    renderer->cell_ = MakeTitleCell(Text::MakeLineMetrics(renderer->description_, *renderer->face_));
    return renderer;
}

//@own: shapes a new string once; a different string drops the rasterized lines
void TitleRenderer::UseString(const std::string& utf8) {
    if (haveString_ && utf8 == string_) return;
    string_ = utf8;
    haveString_ = true;
    lines_.clear();
    Text::ShapeOptions options;
    options.features = features_;
    //@re D CoreText TFont::GetAdvancesForGlyphs
    options.trackingUnits = description_.trackingUnits;
    options.trackLastGlyph = true;
    options.pointSize = description_.pointSize;
    shaped_ = Text::Shape(*face_, string_, options);
    //@own: the full advance, last glyph's track included; TLine::GetBounds drops that amount from the measured width (TextLayoutDefaults.md), but whether the title cell's measure uses that width is open, so it is not applied
    textWidth_ = shaped_.TotalAdvance() * description_.pointSize / face_->UnitsPerEm();
}

//@own: the text's advance in points
double TitleRenderer::TextWidth(const std::string& utf8) {
    UseString(utf8);
    return textWidth_;
}

//@own: the layout for a body size
TitleLayout TitleRenderer::Layout(Size bodyPoints, const std::string& utf8) {
    return LayoutTitle(bodyPoints, TextWidth(utf8), cell_, toolbar_);
}

//@own: the cached line for (scale, appearance, state), rasterized on first use with the baseline and leading edge at their read positions
const TitleRenderer::Entry& TitleRenderer::LineFor(double scale, Appearance appearance, ActiveState state) {
    const Key key{scale, static_cast<int>(appearance), static_cast<int>(state)};
    const auto found = lines_.find(key);
    if (found != lines_.end()) return found->second;
    Timing::Scope timing("paint.title.rasterize");
    // The pen's x: the leading-aligned title's is fixed; a centred one moves with the width, on whole points (rounded or floored), so its
    // fraction is the inset's.
    const double leadingPx = (toolbar_.utility ? TitleTextInset : TitlebarButtonsWidth(toolbar_) + TitleButtonsGap + TitleTextInset) * scale;
    // The baseline does not depend on the width: the rect's y and the cell alone.
    const double baselinePx = LayoutTitle({1000.0, TitleBarHeightOf(toolbar_)}, 0.0, cell_, toolbar_).baseline * scale;
    Text::RasterOptions options;
    options.pointSize = description_.pointSize;
    options.scale = scale;
    options.color = TitleColor(appearance, state);
    options.subpixelOrigin = {leadingPx - std::floor(leadingPx), baselinePx - std::floor(baselinePx)};
    Entry entry;
    entry.line = Text::RasterizeLine(*face_, shaped_, options);
    entry.drawOrigin = {leadingPx, baselinePx};
    return lines_.emplace(key, std::move(entry)).first->second;
}

//@own: where the cached line falls on a body and how far it shows: its offset, the column its clip ends at
TitleRenderer::Placement TitleRenderer::PlaceLine(const Entry& entry, int bodyWidthPx, int bodyHeightPx, double scale) const {
    const Size bodyPoints{bodyWidthPx / scale, bodyHeightPx / scale};
    const TitleLayout layout = LayoutTitle(bodyPoints, textWidth_, cell_, toolbar_);
    //@own: the clip is a hard cut at a whole device pixel, floor(clipRight * scale); how Apple's clip meets a fractional pixel is unread
    const int clipPx = static_cast<int>(std::floor(layout.clipRight * scale));
    Placement placement;
    const double penX = toolbar_.utility || toolbar_.mirroredIn > 0.0 ? layout.textX * scale : entry.drawOrigin.x;
    placement.offsetX = static_cast<int>(std::lround(penX - entry.line.origin.x));
    placement.offsetY = static_cast<int>(std::lround(entry.drawOrigin.y - entry.line.origin.y));
    placement.endX = std::min({entry.line.image.width, clipPx - placement.offsetX, bodyWidthPx - placement.offsetX});
    return placement;
}

//@own: the rasterized line with its place and its visible columns, for a layer's contents
TitleRenderer::Line TitleRenderer::LineOf(int bodyWidthPx, int bodyHeightPx, double scale, const std::string& utf8, Appearance appearance,
                                          ActiveState state) {
    UseString(utf8);
    const Entry& entry = LineFor(scale, appearance, state);
    const Placement placement = PlaceLine(entry, bodyWidthPx, bodyHeightPx, scale);
    if (placement.offsetX < 0 || placement.offsetY < 0)
        throw std::logic_error("NOT VERIFIED: a title line placed left of or above the body, as a layer's contents (Window::TitleRenderer::LineOf)");
    Line line;
    line.image = &entry.line.image;
    line.x = placement.offsetX;
    line.y = placement.offsetY;
    line.visibleWidth = std::max(0, placement.endX);
    line.visibleHeight = std::max(0, std::min(entry.line.image.height, bodyHeightPx - placement.offsetY));
    return line;
}

} // namespace Glassier::Window
