#pragma once

// What a Canvas's function drew, and the layers that show it.
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/LayerView.h>
#include <Glassier/Render/PathField.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Components {

struct CanvasScene {
    std::shared_ptr<const LabelMeasure> measure;
    double scale = 1.0, time = 0.0;
    Appearance appearance = Appearance::Light;
    // A part as the controls' are, in the canvas's points; with a path, the image of it is put in the part when it is shown.
    struct Item {
        ControlOverlay part;
        std::optional<Path> path;
        std::optional<Render::PathStroke> stroke;   // none: the path is filled
        Render::PathPaint paint;                    // no colours: the part's colour
    };
    std::vector<Item> items;
};

struct CanvasDrawing {
    std::function<void(GraphicsContext&, Size)> draw;
    std::shared_ptr<const LabelMeasure> measure;
    bool animates = false;
    double interval = 0.0;
};

class CanvasLayers {
public:
    Render::Layer& Root() { return parts_.Root(); }
    // The function called again where what it drew is no longer what it would, and its parts shown. What moves while it animates.
    NextFrame Update(const std::shared_ptr<const CanvasDrawing>& drawing, const LayerFrame& frame);

private:
    // The image of a path, kept for the path at the same place of the order.
    struct Field {
        explicit Field(Render::Context& context) : image(context) {}
        Render::PathField image;
        std::vector<Material::PathSegment> path;
        std::optional<Render::PathStroke> stroke;
        Render::PathPaint paint;
        std::string key;   // another for each image made
    };
    bool Show(Field& field, const CanvasScene::Item& item, Point offset, ControlOverlay& part);

    std::vector<std::unique_ptr<Field>> fields_;
    std::uint64_t made_ = 0;
    std::shared_ptr<const CanvasDrawing> drawing_;
    CanvasScene scene_;
    Size size_;
    Point offset_;   // of the view's corner from the pixel before it, in pixels
    std::optional<double> since_, due_;   // when it was first drawn, and when it is to be drawn again
    ControlLayers parts_;
};

} // namespace Glassier::Components
