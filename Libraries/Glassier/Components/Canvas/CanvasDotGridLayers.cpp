// Freeform's canvas and dot grid as layers (CanvasDotGridLayers.h; Notes\Settings\SettingsWindow26B131.md, section 5).
#include <Glassier/Components/CanvasDotGridLayers.h>
#include <Glassier/Components/LayerParts.h>

#include <vector>

namespace Glassier::Components {

//@own: the layers' owner holds the render context the tile texture is made on
CanvasDotGridLayers::CanvasDotGridLayers(Render::Context& context) : context_(context) {
    root_.AddSublayer(&outer_);
}

// The tile image is cached by view scale and contents scale (dotGridImageStorageCache); the outer replicator takes the tile's frame and
// repeats it by rows, the inner by columns, each instance the tile layer at its opacity; actions are off, so nothing animates.
//@re D Freeform sub_100E31708
bool CanvasDotGridLayers::Update(Size bounds, double scale, bool dark, std::string* error) {
    if (texture_ == nullptr || scale_ != scale || dark_ != dark) {
        tile_ = CanvasDotTileFor(1.0, scale);
        if (!contents_) contents_ = Render::Contents::Create(context_);
        texture_ = contents_->Set(CanvasDotTileImage(tile_, scale, dark), error);
        if (texture_ == nullptr) return false;
        scale_ = scale, dark_ = dark;
        for (Render::Layer& tile : tiles_) tile.SetContents(texture_, tile_.sidePx, tile_.sidePx);
    }
    const Color canvas = CanvasBackgroundColor(dark);
    SetLayerFrame(root_, {0.0, 0.0, bounds.width, bounds.height});
    root_.SetBackgroundColor(canvas.r, canvas.g, canvas.b, canvas.a);
    root_.SetMasksToBounds(true);
    const CanvasDotGridLayout layout = LayOutCanvasDotGrid(tile_, 1.0, {0.0, 0.0}, bounds);
    SetLayerFrame(outer_, {0.0, 0.0, bounds.width, bounds.height});
    const std::size_t count = static_cast<std::size_t>(layout.rows) * static_cast<std::size_t>(layout.columns);
    while (tiles_.size() < count) {
        Render::Layer& tile = tiles_.emplace_back();
        tile.SetContents(texture_, tile_.sidePx, tile_.sidePx);
    }
    std::vector<Render::Layer*> shown;
    shown.reserve(count);
    for (int row = 0; row < layout.rows; ++row) {
        for (int column = 0; column < layout.columns; ++column) {
            Render::Layer& tile = tiles_[static_cast<std::size_t>(row) * layout.columns + column];
            SetLayerFrame(tile, {layout.origin.x + column * layout.step, layout.origin.y + row * layout.step, layout.tileSize, layout.tileSize});
            tile.SetContentsScale(scale);
            tile.SetOpacity(static_cast<float>(layout.opacity));
            shown.push_back(&tile);
        }
    }
    ArrangeSublayers(outer_, shown);
    return true;
}

} // namespace Glassier::Components
