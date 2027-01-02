#include "Components/ColorPanel/ColorImagePicker.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Runtime/Input.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

// _adjustPointToBounds:'s corner radius and boundsPath's (x and y radius 6), the stroke's width 2 (drawRect:).
//@re D AppKit -[NSColorPickerUserView _adjustPointToBounds:]
constexpr double CornerRadius = 6.0;
// NSColorPickerUser.nib: the palette pop-up 24 high, the options pull-down 25 wide a standard space (8) after it at the trailing edge, the
// view 10 below them to the bottom.
//@own: NSColorPickerUser.nib's constraints, a resource with no function behind it
constexpr double PopUpHeight = 24.0, OptionsWidth = 25.0, OptionsGap = 8.0, ViewGap = 10.0;
// NSColorPickerPointer, 15 x 15 (pointRectAtPoint:: the rect offset by (w - 1) / 2 back).
//@re D AppKit -[NSColorPickerUserView pointRectAtPoint:]
constexpr double PointerSide = 15.0;

// controlBackgroundColor as Aqua.car and DarkAqua.car hold it: white, and 0x1e / 255 grey.
//@re D AppKit -[NSColorPickerUserView drawRect:]
Color ControlBackground(Appearance appearance) {
    const float v = appearance == Appearance::Dark ? static_cast<float>(0x1e / 255.0) : 1.0f;
    return {v, v, v, 1.0f};
}

struct Drawing {
    std::shared_ptr<const Image> picture, pointer;
    Point point;   // y up
    Appearance appearance = Appearance::Light;
};

// _handlePress: (an NSPressGestureRecognizer of minimumPressDuration 0): began and changed take the colour at the clamped point, with
// tracking; ended, cancelled and failed end the tracking and take it once more. setCurrrentPoint: tells the panel only a point that moved.
class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    Input(std::shared_ptr<const Image> picture, std::shared_ptr<std::optional<Point>> point, std::shared_ptr<Size> size, std::function<void(Color, bool)> changed)
        : picture_(std::move(picture)), point_(std::move(point)), size_(std::move(size)), changed_(std::move(changed)) {}

    // acceptsFirstResponder YES (and needsPanelToBecomeKey YES): a press gives it the focus.
    bool Focusable() const override { return true; }
    bool FocusOnPress() const override { return true; }

    // drawFocusRingMask fills boundsPath: the bounds rounded 6.
    //@re D AppKit -[NSColorPickerUserView drawFocusRingMask]
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, CornerRadius}; }

    // moveLeft: (-1, 0), moveRight: (+1, 0), moveUp: (0, +1), moveDown: (0, -1), the view's y up; moveCurrentPointInDirection: steps 1 with
    // Option held, else trunc(width / 60), clamps and sets the point.
    //@re D AppKit -[NSColorPickerUserView moveCurrentPointInDirection:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        if (phase == Runtime::KeyPhase::Up || !*point_) return false;
        Point d{};
        if (key == Runtime::Key::Left) d = {-1.0, 0.0};
        else if (key == Runtime::Key::Right) d = {1.0, 0.0};
        else if (key == Runtime::Key::Up) d = {0.0, 1.0};
        else if (key == Runtime::Key::Down) d = {0.0, -1.0};
        else return false;
        const double step = modifiers.option ? 1.0 : std::trunc(size_->width / 60.0);
        const Point next = ColorImageClamp({(*point_)->x + d.x * step, (*point_)->y + d.y * step}, *size_);
        if (next.x == (*point_)->x && next.y == (*point_)->y) return true;
        *point_ = next;
        if (changed_) changed_(ColorImageAt(picture_.get(), next, *size_), false);
        return true;
    }

    //@re D AppKit -[NSColorPickerUserView _handlePress:]
    void OnPointer(Runtime::PointerPhase phase, Point at, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (phase == Phase::Move || phase == Phase::Leave) return;
        const bool ends = phase == Phase::Up || phase == Phase::Cancel;
        const Point next = ColorImageClamp({at.x, size.height - at.y}, size);
        const bool moved = !*point_ || (*point_)->x != next.x || (*point_)->y != next.y;
        *point_ = next;
        if ((moved || ends) && changed_) changed_(ColorImageAt(picture_.get(), next, size), !ends);
    }

private:
    std::shared_ptr<const Image> picture_;
    std::shared_ptr<std::optional<Point>> point_;
    std::shared_ptr<Size> size_;
    std::function<void(Color, bool)> changed_;
};

//@own: the view's leaf, its point the caller's or the middle
Runtime::Element ImageView(const ColorImagePickerView& view) {
    auto drawing = std::make_shared<Drawing>();
    drawing->picture = view.picture, drawing->pointer = view.pointer;
    drawing->appearance = Runtime::Env<AppearanceKey>();
    const auto point = view.point ? view.point : std::make_shared<std::optional<Point>>();
    Runtime::LeafOptions leaf;
    leaf.kind = ColorImageKind, leaf.mirrors = false;
    // The first drawing puts a point never set at the middle: floor(0.5 * size) on each axis.
    const auto placed = std::make_shared<Size>();
    leaf.sizing = [drawing, point, placed](const Runtime::ProposedSize& p) {
        const Size size{p.width.value_or(0.0), p.height.value_or(0.0)};
        *placed = size;
        if (!*point && size.width > 0.0 && size.height > 0.0) *point = Point{std::floor(size.width * 0.5), std::floor(size.height * 0.5)};
        drawing->point = point->value_or(Point{});
        return size;
    };
    leaf.payload = drawing;
    leaf.input = std::make_shared<Input>(view.picture, point, placed, view.changed);
    return Runtime::Leaf(std::move(leaf));
}

} // namespace

//@re D AppKit -[NSColorPickerUserView _adjustPointToBounds:]
Point ColorImageClamp(Point p, Size bounds) {
    const double minX = 0.0, minY = 0.0, maxX = bounds.width, maxY = bounds.height, r = CornerRadius;
    const auto onCircle = [&](double cx, double cy) -> std::optional<Point> {
        const double dx = p.x - cx, dy = p.y - cy, distance = std::hypot(dx, dy);
        if (distance <= r) return std::nullopt;
        return Point{cx + dx * r / distance, cy + dy * r / distance};
    };
    if (p.y < minY + r) {
        if (p.x < minX + r)
            if (const auto q = onCircle(minX + r, minY + r)) return *q;
        if (p.x > maxX - r)
            if (const auto q = onCircle(maxX - r, minY + r)) return *q;
    } else if (p.y > maxY - r) {
        if (p.x < minX + r)
            if (const auto q = onCircle(minX + r, maxY - r)) return *q;
        if (p.x > maxX - r)
            if (const auto q = onCircle(maxX - r, maxY - r)) return *q;
    }
    return {std::max(std::min(maxX - 1.0, p.x), minX), std::max(std::min(maxY - 1.0, p.y), minY)};
}

//@re D AppKit -[NSColorPickerUserView _getColorFromImageAtPoint:]
Color ColorImageAt(const Image* picture, Point point, Size bounds) {
    if (picture == nullptr || picture->width <= 0 || picture->height <= 0 || bounds.width <= 0.0 || bounds.height <= 0.0) return {1.0f, 1.0f, 1.0f, 1.0f};
    const int x = std::clamp(static_cast<int>(std::floor(point.x / bounds.width * picture->width)), 0, picture->width - 1);
    const int y = std::clamp(static_cast<int>(std::floor((bounds.height - point.y) / bounds.height * picture->height)), 0, picture->height - 1);
    const float* px = &picture->rgba[(static_cast<std::size_t>(y) * picture->width + x) * 4];
    const float a = px[3];
    if (a <= 0.0f) return {0.0f, 0.0f, 0.0f, 0.0f};
    return {px[0] / a, px[1] / a, px[2] / a, a};
}

// provideNewView: of NSColorPickerUser: the nib's two pop-ups over the view.
//@re D AppKit -[NSColorPickerUser provideNewView:]
Runtime::Element ColorImagePickerView::body() {
    std::vector<Runtime::Element> children;
    children.push_back(Runtime::Element(PopUpButton({"Spectrum"_localized}, 0)).Environment<IsEnabledKey>(false));
    std::vector<MenuItem> options;
    for (const std::string& title : {std::string("New from File..."_localized), std::string("Rename..."_localized), std::string("Remove"_localized), std::string("Copy"_localized), std::string("New from Clipboard"_localized)}) {
        MenuItem item;
        item.title = title;
        options.push_back(std::move(item));
    }
    children.push_back(Runtime::Element(ArrowlessPopUp(std::move(options))).Environment<IsEnabledKey>(false));
    children.push_back(ImageView(*this));
    auto rects = [](Size bounds, std::span<Runtime::LayoutChild* const>) {
        const double optionsX = bounds.width - OptionsWidth;
        return std::vector<Rect>{{0.0, 0.0, optionsX - OptionsGap, PopUpHeight},
                                 {optionsX, 0.0, OptionsWidth, PopUpHeight},
                                 {0.0, PopUpHeight + ViewGap, bounds.width, std::max(0.0, bounds.height - PopUpHeight - ViewGap)}};
    };
    return Runtime::CustomLayout(std::make_shared<ColorPanelRects>(rects), std::move(children));
}

// drawRect:: the rounded path filled with controlBackgroundColor, the picture over it 1:1 (it was resized to the integral bounds), the path
// stroked 2 pt in systemFillColor under the clip, then the crosshair at the point snapped to the backing pixels (not clipped).
//@re D AppKit -[NSColorPickerUserView drawRect:]
void AppendColorImages(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorImageKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const Drawing*>(item.payload.get());
        const Rect bounds{origin.x + item.frame.x, origin.y + item.frame.y, std::floor(item.frame.width), std::floor(item.frame.height)};
        ControlOverlay fill;
        fill.frame = bounds, fill.cornerRadius = CornerRadius, fill.color = ControlBackground(d.appearance);
        parts.push_back(std::move(fill));
        if (d.picture) {
            ControlOverlay picture;
            picture.frame = bounds, picture.cornerRadius = CornerRadius, picture.picture = d.picture;
            picture.pictureKey = "spectrum" + std::to_string(d.picture->width);
            parts.push_back(std::move(picture));
        }
        ControlOverlay rim;
        rim.frame = bounds, rim.cornerRadius = CornerRadius, rim.ring = 1.0;
        rim.color = SystemFillColor(HierarchicalLevel::Primary, d.appearance);
        parts.push_back(std::move(rim));
        if (d.pointer) {
            const double px = std::floor(d.point.x * scale) / scale, py = std::floor(d.point.y * scale) / scale;
            const double back = (PointerSide - 1.0) * 0.5;
            ControlOverlay mark;
            mark.frame = {bounds.x + px - back, bounds.y + (item.frame.height - py) - (PointerSide - back), PointerSide, PointerSide};
            mark.picture = d.pointer, mark.pictureKey = "pointer";
            parts.push_back(std::move(mark));
        }
    }
}

} // namespace Glassier::Components
