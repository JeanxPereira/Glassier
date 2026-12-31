// A blueprint backdrop as layers (BlueprintGrid.h).
#include <Glassier/Components/BlueprintGrid.h>
#include <Glassier/Components/LayerParts.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Glassier::Components {

//@own: a pale paper under blue lines, for dark text and controls to read on
BlueprintStyle LightBlueprint() {
    BlueprintStyle style;
    style.paper = {0.92f, 0.95f, 0.99f, 1.0f}, style.lines = {0.16f, 0.42f, 0.86f, 1.0f};
    style.minorOpacity = 0.18f, style.majorOpacity = 0.38f;
    return style;
}

//@own: a blue paper under white lines, for light text and controls to read on
BlueprintStyle DarkBlueprint() {
    BlueprintStyle style;
    style.paper = {0.07f, 0.27f, 0.55f, 1.0f}, style.lines = {1.0f, 1.0f, 1.0f, 1.0f};
    style.minorOpacity = 0.14f, style.majorOpacity = 0.32f;
    return style;
}

//@own: majorEvery cells of the spacing
double BlueprintTileSide(const BlueprintStyle& style) { return style.spacing * std::max(1, style.majorEvery); }

//@own: the lines over the paper, a pixel wide, the major ones stronger
Image BlueprintImage(const BlueprintStyle& style, Size size, double scale) {
    const int w = std::max(1, static_cast<int>(std::lround(size.width * scale))), h = std::max(1, static_cast<int>(std::lround(size.height * scale)));
    Image image = Image::Make(w, h);
    const double step = style.spacing * scale;
    const int major = std::max(1, style.majorEvery);
    // A pixel's line strength: 0 off a line, the minor or the major opacity on one.
    const auto strength = [&](int px) {
        if (step <= 0.0) return 0.0f;
        const double cell = std::floor((px + 0.5) / step);
        const double start = std::floor(cell * step);
        if (static_cast<double>(px) != start) return 0.0f;
        return static_cast<long long>(cell) % major == 0 ? style.majorOpacity : style.minorOpacity;
    };
    std::vector<float> columns(static_cast<std::size_t>(w)), rows(static_cast<std::size_t>(h));
    for (int x = 0; x < w; ++x) columns[static_cast<std::size_t>(x)] = strength(x);
    for (int y = 0; y < h; ++y) rows[static_cast<std::size_t>(y)] = strength(y);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float a = std::max(columns[static_cast<std::size_t>(x)], rows[static_cast<std::size_t>(y)]) * style.lines.a;
            float* const out = &image.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4];
            out[0] = style.paper.r + (style.lines.r - style.paper.r) * a;
            out[1] = style.paper.g + (style.lines.g - style.paper.g) * a;
            out[2] = style.paper.b + (style.lines.b - style.paper.b) * a;
            out[3] = 1.0f;
        }
    return image;
}

//@own: the layers' owner holds the render context the tile is made on
BlueprintGridLayers::BlueprintGridLayers(Render::Context& context) : context_(context) {}

//@own: the tile repeated from the top-left corner over the bounds
bool BlueprintGridLayers::Update(Size bounds, double scale, const BlueprintStyle& style, std::string* error) {
    const double side = BlueprintTileSide(style);
    if (texture_ == nullptr || scale_ != scale || !(style_ == style)) {
        const Image tile = BlueprintImage(style, {side, side}, scale);
        if (!contents_) contents_ = Render::Contents::Create(context_);
        texture_ = contents_->Set(tile, error);
        if (texture_ == nullptr) return false;
        scale_ = scale, style_ = style, sidePx_ = tile.width;
        for (Render::Layer& each : tiles_) each.SetContents(texture_, sidePx_, sidePx_);
    }
    SetLayerFrame(root_, {0.0, 0.0, bounds.width, bounds.height});
    root_.SetBackgroundColor(style.paper.r, style.paper.g, style.paper.b, 1.0f);
    root_.SetMasksToBounds(true);
    const int columns = static_cast<int>(std::ceil(bounds.width / side)), rows = static_cast<int>(std::ceil(bounds.height / side));
    const std::size_t count = static_cast<std::size_t>(std::max(0, columns)) * static_cast<std::size_t>(std::max(0, rows));
    while (tiles_.size() < count) tiles_.emplace_back().SetContents(texture_, sidePx_, sidePx_);
    std::vector<Render::Layer*> shown;
    shown.reserve(count);
    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column) {
            Render::Layer& tile = tiles_[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(column)];
            SetLayerFrame(tile, {column * side, row * side, side, side});
            tile.SetContentsScale(scale);
            shown.push_back(&tile);
        }
    ArrangeSublayers(root_, shown);
    return true;
}

} // namespace Glassier::Components
