#include <Glassier/Components/Slider.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Glassier::Components {

namespace {

//@own: a capsule's corner radius, half its shorter side
double CapsuleRadius(const Rect& rect) {
    return std::min(rect.width, rect.height) * 0.5;
}

//@own: whether the knob turns to glass; the environment flag that also gates it (sub_195DB86FC) is taken as false
bool KnobGlassShown(const SliderDrawing& drawing) {
    // GenericKnob (sub_195E500C8, sub_195E4FB60): the opaque knob at opacity 0 and the glass at 1 when the state is pressed (3) or
    // the knob's isPressed (MacLinearSliderKnob passes state == pressed) and that flag is false.
    return drawing.interaction == InteractionState::Pressed;
}

//@own: whether the knob's frame grows by 1.25; the environment flag that also gates it is taken as false
bool KnobGrown(const SliderDrawing& drawing) {
    return drawing.interaction == InteractionState::Pressed || drawing.interaction == InteractionState::DeeplyPressed;
}

//@own: MacControlFill's four fills (ControlFillLayers) as parts of a capsule's frame
std::vector<SliderPart> ControlFill(SliderPart::Kind kind, Rect frame, bool filled, InteractionState state, Appearance appearance,
                                    bool tinted = false) {
    std::vector<SliderPart> parts;
    for (const ControlFillLayer& layer : ControlFillLayers(tinted ? ControlFillKind::Tint : ControlFillKind::Hierarchical, state, filled, appearance))
        parts.push_back({kind, frame, CapsuleRadius(frame), layer.color, layer.opacity, {}, {}, {}});
    return parts;
}

} // namespace

//@re D DesignLibrary sub_195E16058
Size SliderSize(const SliderDrawing& drawing, const Runtime::ProposedSize& proposal) {
    // BaseSlider.body frames the ZStack to the breadth across the axis and leaves the length to the proposal.
    const double breadth = SliderBreadth(drawing.sizeClass, drawing.tickMarks != 0);
    if (proposal.width) return {*proposal.width, breadth};
    // A nil width: the fill layout answers 10 (MacLinearSliderTrackFillLayout.sizeThatFits) and the knob's UnitPositionLayout its
    // knob, padded by half the knob on each end; the unfilled capsule's own answer is not read (seam SliderIdealWidth).
    const double knob = SliderKnobLength(drawing.sizeClass, drawing.tickMarks != 0);
    return {std::max(10.0, knob + knob * 0.5 + knob * 0.5), breadth};
}

//@re D DesignLibrary sub_195E14998
std::vector<SliderPart> SliderParts(const SliderDrawing& drawing, Size size, std::vector<std::string>* seamsOut) {
    std::vector<std::string> seams;
    std::vector<SliderPart> parts;
    const bool ticks = drawing.tickMarks != 0;
    const double thickness = SliderTrackThickness(drawing.sizeClass);
    const double knobLength = SliderKnobLength(drawing.sizeClass, ticks);
    const double breadth = SliderBreadth(drawing.sizeClass, ticks);
    const double trackY = (size.height - thickness) * 0.5;

    // The track (sub_195E1623C): the unfilled MacControlFill at rest, then the fill with the slider's state, both capsules of the
    // track's thickness, centred across the axis. Neither when the caller draws its own.
    const Rect track{0.0, trackY, size.width, thickness};
    if (!drawing.ownTrack) for (SliderPart& part : ControlFill(SliderPart::Kind::Track, track, false, InteractionState::Idle, drawing.appearance)) parts.push_back(part);
    const SliderFillSpan span = SliderFill(drawing.value, drawing.neutralValue, size.width, knobLength);
    const Rect fill{span.center - span.length * 0.5, trackY, span.length, thickness};
    if (!drawing.ownTrack) for (SliderPart& part : ControlFill(SliderPart::Kind::Fill, fill, true, drawing.interaction, drawing.appearance, drawing.appearsActive)) parts.push_back(part);
    seams.emplace_back("ControlFillBorder: MacControlFill's 1 pt ControlBorderShapeStyle stroke (sub_195F8A484) is not drawn");
    seams.emplace_back("AppearsActive: the fill's kind is 1 while the window appears active (sub_195DB86FC in sub_195E1670C reads "
                       "appearsActive); the host does not hand the window's state to the Runtime, the drawing's flag decides");
    if (ticks) seams.emplace_back("SliderTickMarks: the tick marks' size and placement are not read; they are not drawn");

    // The knob (MacLinearSliderKnob.body): its size along and across, centred on the value; grown by 1.25 when pressed.
    const double center = SliderKnobCenter(drawing.value, size.width, knobLength);
    const double scale = KnobGrown(drawing) ? SliderKnobPressedScale : 1.0;
    const double width = knobLength * scale;
    const double height = breadth * scale;
    const Rect knob{center - width * 0.5, size.height * 0.5 - height * 0.5, width, height};
    const bool glass = KnobGlassShown(drawing);

    // At rest (sub_195E4F7D4): Color.white with drop shadows of black at 0.1, radius 2 at y 1, then radius 12 at y 3.
    SliderPart opaque{SliderPart::Kind::KnobFill, knob, CapsuleRadius(knob), Color{1.0f, 1.0f, 1.0f, 1.0f}, glass ? 0.0 : 1.0,
                      {}, {}, {}};
    opaque.shadows = KnobShadows();
    parts.push_back(opaque);
    // Its 1 pt ControlBorderShapeStyle stroke: the colour is ControlBorderShapeStyle.resolve's, not ported (seam).
    parts.push_back({SliderPart::Kind::KnobStroke, knob, CapsuleRadius(knob), std::nullopt, glass ? 0.0 : 1.0, {}, {}, {}});
    seams.emplace_back("KnobBorder: the knob's ControlBorderShapeStyle stroke (sub_195F8A484, 2 in light, 0 in dark) is not resolved");

    // Pressed (sub_195E4FB60): Color.clear with materialEffect(GlassMaterialProvider(.slider), size: the knob's geometry).
    SliderPart lens{SliderPart::Kind::KnobGlass, knob, CapsuleRadius(knob), Color{0.0f, 0.0f, 0.0f, 0.0f}, glass ? 1.0 : 0.0, {}, {}, {}};
    lens.glass = SliderKnobGlass{GlassMaterialConfiguration::Slider, {width, height}, drawing.appearance, drawing.diffusion};
    // flexInteraction(liquidLens) on the knob's frame (its unscaled size); enabled by Solarium.FlexiGlassMacOS and not
    // _CFMZEnabled, feature flags not read here (seam).
    SliderKnobFlex flex;
    flex.settings = GlassFlexSettingsOf(GlassFlexVariant::LiquidLens, {knobLength, breadth});
    flex.activation = KnobGrown(drawing) ? FlexActivation::AlwaysActive : FlexActivation::Inactive;
    flex.movementSource = KnobGrown(drawing);
    lens.flex = flex;
    seams.emplace_back("FlexiGlassMacOS: whether the knob's flex is enabled follows feature flags not read");
    parts.push_back(lens);

    if (seamsOut) seamsOut->insert(seamsOut->end(), seams.begin(), seams.end());
    return parts;
}

//@re D DesignLibrary DesignLibrary.MacLinearSlider.body_getter
Runtime::LeafOptions SliderView::Leaf() const {
    auto drawing = std::make_shared<SliderDrawing>();
    drawing->value = std::clamp(value, 0.0, 1.0);
    drawing->neutralValue = std::clamp(neutralValue, 0.0, 1.0);
    drawing->interaction = interaction;
    drawing->tickMarks = tickMarks;
    drawing->motion = motion;
    drawing->ownTrack = ownTrack;
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    drawing->diffusion = Runtime::Env<GlassDiffusionKey>();
    drawing->seams.emplace_back("SliderBounds: SwiftUI's mapping of a value in bounds to the normalized value, and its step, are not read");
    drawing->seams.emplace_back("SliderEdgePaddingCondition: MacLinearSlider's edge padding is applied under an environment flag not "
                                "identified; it is not applied");
    std::shared_ptr<const SliderDrawing> shared = drawing;
    return {SliderKind, [shared](const Runtime::ProposedSize& proposal) { return SliderSize(*shared, proposal); }, {}, shared, {}};
}

//@own: the slider's leaf alone, its interaction the caller's
Runtime::Element SliderView::body() const {
    return Runtime::Leaf(Leaf());
}

//@own: Slider(value:) with a normalized value as a Runtime view
Runtime::Element Slider(double value, InteractionState interaction) {
    return SliderView{value, 0.0, interaction, 0};
}

//@own: host pointer events through the read gesture start (sub_195E55DEC) and update (sub_195E549F8); SwiftUI's routing is not ported
std::optional<double> SliderTracker::Handle(Event event, Point point, Size size, double knobLength, double value) {
    // BaseSlider's content shape is the Rectangle of its frame.
    inside_ = event != Event::Leave && point.x >= 0.0 && point.y >= 0.0 && point.x <= size.width && point.y <= size.height;
    if (event == Event::Down && inside_) {
        // The gesture's start: the knob's centre at the value, the pointer's position along the axis; a press farther than half
        // the knob from the centre takes no offset and the knob jumps under the pointer (the branch taken when the event mask is
        // disjoint from the set at unk_1EB9C6948, not read: seam SliderGestureEventMask), else the offset keeps it in place.
        const double center = knobLength * 0.5 + (size.width - knobLength) * value;
        offset_ = std::fabs(point.x - center) > knobLength * 0.5 ? 0.0 : center - point.x;
        pressed_ = true;
        const double at = SliderValueAt(point.x, offset_, size.width, knobLength);
        motion_->Press(at);
        return at;
    }
    if (event == Event::Move && pressed_) {
        motion_->Drag();
        return SliderValueAt(point.x, offset_, size.width, knobLength);
    }
    if (event == Event::Up || event == Event::Leave) pressed_ = false;
    return std::nullopt;
}

//@own: the state the tracker gives: pressed while a press lasts, rollover while the pointer is inside
InteractionState SliderTracker::State() const {
    if (pressed_) return InteractionState::Pressed;
    return inside_ ? InteractionState::Rollover : InteractionState::Idle;
}

// The press's value on the spring, any other at once; the clock steps the spring.
//@re D DesignLibrary sub_195E55DEC
double SliderValueMotion::Step(double value, double time) {
    if (!started_) {
        spring_.Jump(value), started_ = true, last_ = time;
        return value;
    }
    spring_.Advance(last_ ? std::max(0.0, time - *last_) : 0.0);
    last_ = time;
    if (spring_.Target() != value) {
        if (press_ && *press_ == value) spring_.SetTarget(value);
        else spring_.Jump(value);
        press_.reset();
    }
    return spring_.Value();
}

} // namespace Glassier::Components
