#include <Glassier/Components/ActionButton.h>

#include <Glassier/Components/PlainButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>

#include <utility>

namespace Glassier::Components {

namespace {

// The input of one description of a button, over what its node keeps.
class Input final : public GlassButtonInput {
public:
    //@own: a button's input over its drawing
    Input(const ActionButtonView& view, std::shared_ptr<const GlassButtonDrawing> drawing, bool enabled)
        : view_(view), motion_(*view.motion), drawing_(std::move(drawing)), enabled_(enabled) {}

    //@own: the glass's shape decides what is hit
    bool Contains(Point point, Size size) const override { return GlassButtonContains(drawing_->shape, size, point, drawing_->controlSize); }

    //@own: the press and the hover to the tracker, the stream to the flex
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        Rect glass{0.0, 0.0, size.width, size.height};
        for (const GlassButtonPart& part : GlassButtonParts(*drawing_, size))
            if (part.kind == GlassButtonPart::Kind::Glass) glass = part.frame;
        const bool fired = enabled_ && motion_->Pointer(phase, point, size, *drawing_, glass);
        if (enabled_ && *view_.interaction != motion_->State()) view_.interaction = motion_->State();
        if (fired && view_.action) view_.action();
    }

    //@own: space presses the focused button (performClick:)
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || key != Runtime::Key::Space || phase != Runtime::KeyPhase::Down) return false;
        if (view_.action) view_.action();
        return true;
    }
    bool Focusable() const override { return enabled_; }
    //@own: the glass's shape
    FocusShape Focus(Size size) const override {
        const Rect frame = BorderShapeFrame(drawing_->shape, {0.0, 0.0, size.width, size.height});
        return {frame, BorderShapeCornerRadius(drawing_->shape, drawing_->controlSize, frame)};
    }
    GlassButtonMotion& Motion() override { return *motion_; }

private:
    ActionButtonView view_;
    std::shared_ptr<GlassButtonMotion> motion_;
    std::shared_ptr<const GlassButtonDrawing> drawing_;
    bool enabled_;
};

} // namespace

//@own: one pointer event to the press and, through the flex's router, to its long press: the stream is opened by the press that arms the button
bool GlassButtonMotion::Pointer(Runtime::PointerPhase phase, Point point, Size size, const GlassButtonDrawing& drawing, const Rect& glass) {
    using Phase = Runtime::PointerPhase;
    using Event = ButtonTracker::Event;
    const bool leaves = phase == Phase::Leave || phase == Phase::Cancel;
    const Event event = phase == Phase::Down ? Event::Down : phase == Phase::Up ? Event::Up : leaves ? Event::Leave : Event::Move;
    const bool touch = drawing.phone.has_value();
    glass_.SetPointer(touch ? FlexPointer::Touch : FlexPointer::Mouse);
    const bool fired = tracker_.Handle(event, point, drawing.shape, size, drawing.controlSize, touch ? ButtonPointerKind::Touch : ButtonPointerKind::Mouse);
    if (phase != Phase::Down || tracker_.State() == InteractionState::Pressed) glass_.Pointer(phase, point, glass);
    return fired;
}

//@own: the place of a gesture as the pointer's events
void GlassButtonMotion::Follow(std::optional<Point> at, const GlassButtonDrawing& drawing) {
    const std::optional<Point> last = std::exchange(followed_, at);
    if (!at && !last) return;
    Pointer(!at ? Runtime::PointerPhase::Up : last ? Runtime::PointerPhase::Drag : Runtime::PointerPhase::Down, at ? *at : *last, laid_, drawing,
            BorderShapeFrame(drawing.shape, {0.0, 0.0, laid_.width, laid_.height}));
}

//@own: the flex and the glow run on to `time` in the button's space
void GlassButtonMotion::Step(const GlassButtonHit& hit, double time) {
    laid_ = {hit.frame.width, hit.frame.height};
    glass_.Step(hit.flex, hit.glassFrame, {hit.frame.x, hit.frame.y}, time);
}

namespace {

//@re D AppKit -[NSButtonCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const GlassButtonDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Button, node.enabled = d.interaction != InteractionState::Disabled;
    node.label = d.title.empty() && d.systemImage ? SymbolWords(*d.systemImage) : d.title;
    node.press = Runtime::AccessibilityPress(item);
}

} // namespace

//@own: the glass button's leaf with its input, or the plain button
Runtime::Element ActionButtonView::body() {
    if (HasPlainButtonStyle()) return PlainButton(PlainButtonLabel(title, systemImage), action);
    if (const auto style = Runtime::Env<ButtonStyleKey>(); style && style->Pushes())
        return PushButtonView{.title = title, .action = action, .prominent = style->kind == ButtonStyle::Kind::BorderedProminent, .symbol = systemImage};
    const bool enabled = Runtime::Env<IsEnabledKey>();
    Runtime::LeafOptions leaf = GlassButtonView{title, systemImage, enabled ? *interaction : InteractionState::Disabled}.Leaf();
    (*motion)->SetEnabled(enabled);
    leaf.input = std::make_shared<Input>(*this, std::static_pointer_cast<const GlassButtonDrawing>(leaf.payload), enabled);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: Button(title) { action }
Runtime::Element ActionButton(std::string title, std::function<void()> action) {
    return ActionButtonView{std::move(title), std::nullopt, std::move(action)};
}

//@own: Button(title, systemImage:) { action }
Runtime::Element ActionButton(std::string title, std::string systemImage, std::function<void()> action) {
    return ActionButtonView{std::move(title), std::move(systemImage), std::move(action)};
}

} // namespace Glassier::Components
