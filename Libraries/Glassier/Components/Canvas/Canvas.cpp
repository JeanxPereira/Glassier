#include "CanvasScene.h"

#include "Components/Primitives/PartLooks.h"
#include <Glassier/Components/Button.h>
#include <Glassier/Components/HierarchicalColors.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a line of text as a control's part
ControlOverlay LookOf(const std::string& text, const CanvasText& style) {
    ControlOverlay look;
    look.text = text, look.pointSize = style.pointSize;
    look.medium = style.medium, look.semibold = style.semibold, look.bold = style.bold, look.monospaced = style.monospaced;
    return look;
}

//@own: the frame of a size whose anchor is at a point
Rect Anchored(Point at, Size size, Runtime::UnitPoint anchor) { return {at.x - size.width * anchor.x, at.y - size.height * anchor.y, size.width, size.height}; }

//@own: how far a coordinate is into its pixel, a 256th of it told from another
double IntoPixel(double pixels) { return std::floor((pixels - std::floor(pixels)) * 256.0 + 0.5) / 256.0; }

//@own: whether two paths are the same
bool Same(std::span<const Material::PathSegment> a, std::span<const Material::PathSegment> b) {
    return std::ranges::equal(a, b, [](const Material::PathSegment& x, const Material::PathSegment& y) { return x.kind == y.kind && std::ranges::equal(x.p, y.p); });
}

//@own: the line as the image of a path has it
Render::PathStroke StrokeOf(const StrokeStyle& style) { return {style.width, style.roundCap, style.from, style.to, style.dash, style.dashPhase}; }

struct CanvasView {
    std::function<void(GraphicsContext&, Size)> draw;
    CanvasOptions options;
    //@own: the layers of what the function draws, with the environment's measure for its texts
    Runtime::Element body() const {
        const auto drawing = std::make_shared<const CanvasDrawing>(CanvasDrawing{draw, Runtime::Env<LabelMeasureKey>(), options.animates, options.interval});
        return LayerView<CanvasLayers>([](Render::Context&) { return std::make_unique<CanvasLayers>(); },
                                       [drawing](CanvasLayers& layers, const LayerFrame& frame) { return layers.Update(drawing, frame); }, {.input = options.input});
    }
};

} // namespace

//@own: see the header
Runtime::Element Canvas(std::function<void(GraphicsContext&, Size)> draw, CanvasOptions options) { return CanvasView{std::move(draw), std::move(options)}; }

//@own: see the header
Gradient Gradient::Linear(std::vector<Color> colors, Point from, Point to, std::vector<double> places) {
    return {false, std::move(colors), std::move(places), from, to, 0.0, 0.0};
}

//@own: see the header
Gradient Gradient::Radial(std::vector<Color> colors, Point center, double startRadius, double endRadius, std::vector<double> places) {
    return {true, std::move(colors), std::move(places), center, {}, startRadius, endRadius};
}

//@own: the corners are the last clip's
void GraphicsContext::Clip(const Rect& rect, double cornerRadius) {
    Rect next{origin_.x + rect.x, origin_.y + rect.y, std::max(rect.width, 0.0), std::max(rect.height, 0.0)};
    if (clip_) {
        const double right = std::min(next.x + next.width, clip_->x + clip_->width), bottom = std::min(next.y + next.height, clip_->y + clip_->height);
        next.x = std::max(next.x, clip_->x), next.y = std::max(next.y, clip_->y);
        next.width = std::max(right - next.x, 0.0), next.height = std::max(bottom - next.y, 0.0);
    }
    clip_ = next, clipRadius_ = std::min(cornerRadius, std::min(next.width, next.height) * 0.5);
}

//@own: the origin moved
void GraphicsContext::TranslateBy(double x, double y) { origin_.x += x, origin_.y += y; }

//@own: a plain shape as a layer's fill, any other path as its image
void GraphicsContext::Fill(const Path& path, const Color& color) {
    if (path.Empty()) return;
    CanvasScene::Item item;
    item.part.color = color, item.part.opacity = opacity, item.part.clip = clip_, item.part.clipRadius = clipRadius_;
    if (const auto& plain = path.Plain()) {
        item.part.frame = {origin_.x + plain->frame.x, origin_.y + plain->frame.y, plain->frame.width, plain->frame.height};
        item.part.cornerRadius = plain->cornerRadius, item.part.continuous = plain->continuous;
    } else {
        item.path = path.MovedBy(origin_.x, origin_.y);
    }
    scene_->items.push_back(std::move(item));
}

//@own: a whole rectangle's or circular corners' as a layer's border, any other as its image
void GraphicsContext::Stroke(const Path& path, const Color& color, const StrokeStyle& style) {
    if (path.Empty() || style.width <= 0.0 || style.to <= style.from) return;
    CanvasScene::Item item;
    item.part.color = color, item.part.opacity = opacity, item.part.clip = clip_, item.part.clipRadius = clipRadius_;
    if (const auto& plain = path.Plain(); plain && !plain->continuous && style.from <= 0.0 && style.to >= 1.0 && style.dash.empty()) {
        const double half = style.width * 0.5;
        item.part.frame = {origin_.x + plain->frame.x - half, origin_.y + plain->frame.y - half, plain->frame.width + style.width, plain->frame.height + style.width};
        item.part.cornerRadius = plain->cornerRadius > 0.0 ? plain->cornerRadius + half : 0.0, item.part.ring = style.width;
    } else {
        item.path = path.MovedBy(origin_.x, origin_.y);
        item.stroke = StrokeOf(style);
    }
    scene_->items.push_back(std::move(item));
}

//@own: a path's image in the gradient's colours, a plain shape's too, as a layer has one colour alone
void GraphicsContext::Painted(const Path& path, const Gradient& gradient, const StrokeStyle* style) {
    if (path.Empty() || gradient.colors_.empty()) return;
    CanvasScene::Item item;
    item.part.color = {1.0f, 1.0f, 1.0f, 1.0f}, item.part.opacity = opacity, item.part.clip = clip_, item.part.clipRadius = clipRadius_;
    item.path = path.MovedBy(origin_.x, origin_.y);
    if (style != nullptr) item.stroke = StrokeOf(*style);
    item.paint.radial = gradient.radial_;
    item.paint.from = {origin_.x + gradient.from_.x, origin_.y + gradient.from_.y}, item.paint.to = {origin_.x + gradient.to_.x, origin_.y + gradient.to_.y};
    item.paint.startRadius = gradient.startRadius_, item.paint.endRadius = gradient.endRadius_;
    const std::size_t count = gradient.colors_.size();
    double last = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double even = count > 1 ? static_cast<double>(i) / static_cast<double>(count - 1) : 0.0;
        last = std::max(last, std::clamp(i < gradient.places_.size() ? gradient.places_[i] : even, 0.0, 1.0));
        item.paint.stops.push_back({gradient.colors_[i], last});
    }
    scene_->items.push_back(std::move(item));
}

//@own: inside the path
void GraphicsContext::Fill(const Path& path, const Gradient& gradient) { Painted(path, gradient, nullptr); }

//@own: along the path
void GraphicsContext::Stroke(const Path& path, const Gradient& gradient, const StrokeStyle& style) {
    if (style.width > 0.0 && style.to > style.from) Painted(path, gradient, &style);
}

//@own: a line of text by its anchor
void GraphicsContext::Draw(const std::string& text, Point at, const CanvasText& style) {
    if (text.empty()) return;
    CanvasScene::Item item{LookOf(text, style), std::nullopt, std::nullopt, {}};
    item.part.frame = Anchored({origin_.x + at.x, origin_.y + at.y}, Measure(text, style), style.anchor);
    item.part.color = style.color ? *style.color : HierarchicalColor(HierarchicalLevel::Primary, scene_->appearance);
    item.part.opacity = opacity, item.part.clip = clip_, item.part.clipRadius = clipRadius_;
    scene_->items.push_back(std::move(item));
}

//@own: a symbol by its anchor
void GraphicsContext::DrawSymbol(const std::string& name, Point at, const CanvasSymbol& style) {
    CanvasScene::Item item;
    item.part.symbol = name, item.part.pointSize = style.pointSize;
    item.part.frame = Anchored({origin_.x + at.x, origin_.y + at.y}, MeasureSymbol(name, style), style.anchor);
    item.part.color = style.color ? *style.color : HierarchicalColor(HierarchicalLevel::Primary, scene_->appearance);
    item.part.opacity = opacity, item.part.clip = clip_, item.part.clipRadius = clipRadius_;
    scene_->items.push_back(std::move(item));
}

//@own: an image over its rectangle
void GraphicsContext::Draw(std::shared_ptr<const Image> image, const Rect& rect, double cornerRadius) {
    if (!image) return;
    CanvasScene::Item item;
    item.part.pictureKey = KeyOf(image), item.part.picture = std::move(image);
    item.part.frame = {origin_.x + rect.x, origin_.y + rect.y, rect.width, rect.height}, item.part.cornerRadius = cornerRadius;
    item.part.opacity = opacity, item.part.clip = clip_, item.part.clipRadius = clipRadius_;
    scene_->items.push_back(std::move(item));
}

//@own: nothing without a measure
Size GraphicsContext::Measure(const std::string& text, const CanvasText& style) const {
    return scene_->measure ? TextLineSize(*scene_->measure, LookOf(text, style), scene_->scale) : Size{};
}

//@own: nothing without a measure of symbols
Size GraphicsContext::MeasureSymbol(const std::string& name, const CanvasSymbol& style) const {
    const auto size = scene_->measure ? scene_->measure->MeasureSymbolAt(name, style.pointSize, scene_->scale, Symbol::MediumRegularScalars) : std::nullopt;
    return size.value_or(Size{});
}

//@own: accessor
Appearance GraphicsContext::ColorScheme() const { return scene_->appearance; }
//@own: accessor
double GraphicsContext::Scale() const { return scene_->scale; }
//@own: accessor
double GraphicsContext::Time() const { return scene_->time; }

// The image is made on the window's own pixels, at any scale: the path is in pixels there, from the pixel the view's corner is in.
//@own: the part with the path's image, false for a path that covers nothing
bool CanvasLayers::Show(Field& field, const CanvasScene::Item& item, Point offset, ControlOverlay& part) {
    const double scale = scene_.scale;
    const Path path = item.path->Transformed({scale, 0.0, 0.0, scale, offset.x, offset.y});
    std::optional<Render::PathStroke> stroke = item.stroke;
    if (stroke) {
        stroke->width *= scale, stroke->dashPhase *= scale;
        for (double& length : stroke->dash) length *= scale;
    }
    Render::PathPaint paint = item.paint;
    paint.from = {paint.from.x * scale + offset.x, paint.from.y * scale + offset.y}, paint.to = {paint.to.x * scale + offset.x, paint.to.y * scale + offset.y};
    paint.startRadius *= scale, paint.endRadius *= scale;
    std::string error;
    const std::optional<Render::PathFieldImage> image = stroke ? field.image.SetStroke(path.Segments(), *stroke, 1.0, &error, paint) : field.image.SetCoverage(path.Segments(), 1.0, &error, paint);
    if (!image) return field.key.clear(), false;
    if (field.key.empty() || field.stroke != stroke || field.paint != paint || !Same(field.path, path.Segments())) {
        field.key = "path " + std::to_string(++made_);
        field.path.assign(path.Segments().begin(), path.Segments().end()), field.stroke = stroke, field.paint = paint;
    }
    part.frame = {(image->frame.x - offset.x) / scale, (image->frame.y - offset.y) / scale, image->frame.width / scale, image->frame.height / scale};
    part.texture = image->texture, part.textureWidth = image->width, part.textureHeight = image->height, part.pictureKey = field.key;
    // The image is white, or has the paint's colours under a white part: the colour multiplies it.
    part.multiply = {part.color.r, part.color.g, part.color.b, 1.0f}, part.opacity *= part.color.a;
    return true;
}

// The frames of an interval keep to its steps from the first one, a frame that comes a little before its step being that step's: display frames are not
// exactly where they are due, and one taken for early would leave the canvas a whole display frame behind.
//@own: see the header
NextFrame CanvasLayers::Update(const std::shared_ptr<const CanvasDrawing>& drawing, const LayerFrame& frame) {
    const bool animates = drawing->animates && frame.time.has_value();
    if (animates && !since_) since_ = *frame.time;
    const bool paced = animates && drawing->interval > 0.0;
    const double early = paced ? std::min(drawing->interval * 0.25, 0.004) : 0.0;
    const bool due = animates && (!paced || !due_ || *frame.time >= *due_ - early);
    const NextFrame same = paced && !due ? NextFrame::At(*due_) : NextFrame(false);
    const Point offset{IntoPixel(frame.origin.x * frame.scale), IntoPixel(frame.origin.y * frame.scale)};
    const bool drawn = drawing == drawing_ && size_ == frame.size && scene_.scale == frame.scale && scene_.appearance == frame.appearance && !due;
    if (drawn && offset == offset_) return same;
    if (!drawn) {
        scene_ = {drawing->measure, frame.scale, animates ? *frame.time - *since_ : scene_.time, frame.appearance, {}};
        GraphicsContext context(scene_);
        if (drawing->draw && frame.size.width > 0.0 && frame.size.height > 0.0) drawing->draw(context, frame.size);
    }
    if (!drawing_) parts_.SetFonts(frame.context, frame.fonts);
    drawing_ = drawing, size_ = frame.size, offset_ = offset;
    std::vector<ControlOverlay> parts;
    std::size_t used = 0;
    for (const CanvasScene::Item& item : scene_.items) {
        ControlOverlay part = item.part;
        if (item.path) {
            if (used == fields_.size()) fields_.push_back(std::make_unique<Field>(frame.context));
            if (!Show(*fields_[used++], item, offset, part)) continue;
        }
        parts.push_back(std::move(part));
    }
    parts_.Update(frame.layers, parts, {}, frame.size, frame.scale);
    // Those that nothing shows any longer.
    fields_.resize(used);
    if (!paced) return due_.reset(), animates;
    if (due) due_ = *since_ + (std::floor((*frame.time - *since_ + early) / drawing->interval) + 1.0) * drawing->interval;
    return NextFrame::At(*due_);
}

} // namespace Glassier::Components
