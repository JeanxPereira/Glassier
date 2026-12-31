#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassInteraction.h>
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Runtime/Input.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

// A glass button that takes its own input on the Runtime: Button(title, systemImage:) { action }, its hover and press by ButtonTracker,
// its glass's interactive flex and glow by the routing read in FlexPointerRouting.h and Material/Glow.
namespace Glassier::Components {

// What a button keeps between descriptions: the press, the flex and the glow.
class GlassButtonMotion {
public:
    // A pointer event in the button's coordinates; true when the action fires.
    bool Pointer(Runtime::PointerPhase phase, Point point, Size size, const GlassButtonDrawing& drawing, const Rect& glass);
    // A press on a glass that is not a button: where it is in the glass, none once it is over.
    void Follow(std::optional<Point> at, const GlassButtonDrawing& drawing);
    void SetEnabled(bool enabled) { tracker_.SetEnabled(enabled); }
    InteractionState State() const { return tracker_.State(); }

    // The frame at `time` for the button as it was laid out: the flex and the glow run on to it.
    void Step(const GlassButtonHit& hit, double time);
    GlassFlexTransform Flex() const { return glass_.Flex(); }
    Material::Glow::GlowValues Glow() const { return glass_.Glow(); }
    bool NeedsFrame() const { return glass_.NeedsFrame(); }
    // The size it was laid out at, as of the last Step.
    Size Laid() const { return laid_; }

private:
    Size laid_{};
    std::optional<Point> followed_;
    ButtonTracker tracker_;
    GlassInteraction glass_;
};

// A button's input, for the host of its scene.
class GlassButtonInput : public Runtime::InputHandler {
public:
    virtual GlassButtonMotion& Motion() = 0;
};

struct ActionButtonView {
    std::string title;
    std::optional<std::string> systemImage;
    std::function<void()> action;
    Runtime::State<InteractionState> interaction = InteractionState::Idle;
    Runtime::State<std::shared_ptr<GlassButtonMotion>> motion = std::make_shared<GlassButtonMotion>();
    Runtime::Element body();
};

Runtime::Element ActionButton(std::string title, std::function<void()> action);
Runtime::Element ActionButton(std::string title, std::string systemImage, std::function<void()> action);

} // namespace Glassier::Components
