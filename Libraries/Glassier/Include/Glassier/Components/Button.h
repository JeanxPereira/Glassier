#pragma once

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ButtonGesture.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Components/GlassFlex.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's Button with the glass button styles, on the Runtime (M3 Stage 6.2), as macOS 27.2.1 builds it: SwiftUI's
// GlassButtonStyle / GlassProminentButtonStyle hand the button to DesignLibrary's MacGlassButton, whose body is read in
// GlassButtonMetrics.h. Notes: DesignLibrary\GlassButton.md.
//
// The button is a Runtime leaf: its size is the label's (LabelMeasureKey) with the flexible horizontal padding and the vertical
// padding of its size class; its draw item carries a GlassButtonDrawing, which GlassButtonParts turns into the glass shape, the
// fill and stroke of the background and the label. The interaction state (hover, press) is the host's to drive
// (ButtonTracker): the Runtime routes no events.
namespace Glassier::Components {

// SwiftUI's Glass (6.1, as far as the button needs it): the variant, an optional tint, and whether it is interactive.
struct Glass {
    enum class Variant { Regular, Clear, Identity };
    Variant variant = Variant::Regular;
    std::optional<Color> tint;
    bool isInteractive = false;

    static Glass Regular();
    static Glass Clear();
    static Glass Identity();
    Glass Tint(std::optional<Color> color) const;
    Glass Interactive(bool interactive = true) const;
    bool operator==(const Glass& other) const;
};

// The button styles: `.glass`, `.glass(Glass)`, `.glassProminent`, `.plain` (PlainButton.h), and the push button's (PushButton.h): `.bordered`,
// `.borderedProminent`, `.accessoryBar`, whose border shows only under the pointer or while it is on, and `.accessoryBarAction`.
struct ButtonStyle {
    enum class Kind { Glass, GlassProminent, Plain, Bordered, BorderedProminent, AccessoryBar, AccessoryBarAction };
    Kind kind = Kind::Glass;
    std::optional<Components::Glass> glass; // `.glass(Glass)`'s argument

    static ButtonStyle GlassStyle();
    static ButtonStyle GlassStyle(Components::Glass glass);
    static ButtonStyle GlassProminent();
    static ButtonStyle Plain();
    static ButtonStyle Bordered();
    static ButtonStyle BorderedProminent();
    static ButtonStyle AccessoryBar();
    static ButtonStyle AccessoryBarAction();
    // Whether it is one of the push button's.
    bool Pushes() const;
    bool operator==(const ButtonStyle&) const = default;
};

// Environment keys the button reads.
struct ButtonStyleKey {
    using Value = std::optional<ButtonStyle>;
    static Value DefaultValue();
};
struct ControlSizeKey {
    using Value = ControlSize;
    static Value DefaultValue();
};
// Whether the program gave the size: a control with another of its own in a grouped Form takes that where it did not.
struct ControlSizeStatedKey {
    using Value = bool;
    static bool DefaultValue() { return false; }
};
struct AppearanceKey {
    using Value = Appearance;
    static Value DefaultValue();
};
struct DisplayScaleKey {
    using Value = double;
    static Value DefaultValue();
};
// EnvironmentValues.appearsActive: whether the window looks active.
struct AppearsActiveKey {
    using Value = bool;
    static bool DefaultValue() { return true; }
};

// EnvironmentValues.backgroundProminence: increased over the emphasized selection of a list, where a primary text is white.
enum class BackgroundProminence : std::uint8_t { Standard, Increased };
struct BackgroundProminenceKey {
    using Value = BackgroundProminence;
    static Value DefaultValue() { return BackgroundProminence::Standard; }
};

// A hierarchical level's colour for the view that is described, by its foreground style, its appearance and its background's prominence.
Color LevelColor(HierarchicalLevel level);

// EnvironmentValues.isEnabled.
struct IsEnabledKey {
    using Value = bool;
    static bool DefaultValue() { return true; }
};

// minimumScaleFactor(_:): the smallest part of its size a text that does not fit shrinks to, before it ends in an ellipsis; 1 for none.
struct MinimumScaleFactorKey {
    using Value = double;
    static double DefaultValue() { return 1.0; }
};

// lineLimit(_:): the most lines a text has, one at the least; nullopt for as many as it needs.
struct LineLimitKey {
    using Value = std::optional<int>;
    static Value DefaultValue() { return std::nullopt; }
};

// multilineTextAlignment(_:): where the lines of a text stand in the width of the widest one.
enum class TextAlignment : std::uint8_t { Leading = 0, Center = 1, Trailing = 2 };
struct TextAlignmentKey {
    using Value = TextAlignment;
    static Value DefaultValue() { return TextAlignment::Leading; }
};

struct LabelMeasureKey {
    using Value = std::shared_ptr<const LabelMeasure>;
    static Value DefaultValue();
};

// DesignLibrary.ControlContext, an OptionSet (EnvironmentValues.controlContext, `__Key_controlContext`): `.bar` is 1
// (`static ControlContext.bar.getter`, once-initializer sub_195F830B0 stores 1) and `.glass` 2 (0x195f830dc, `MOV W9, #2`).
// ToolbarView.body writes [.bar, .glass]. The empty set by default (0x195d8cb94).
inline constexpr std::uint8_t ControlContextBar = 1;
inline constexpr std::uint8_t ControlContextGlass = 2;
struct ControlContextKey {
    using Value = std::uint8_t;
    static Value DefaultValue();
};

// The toolbar group (ToolbarPlatterView) a view is an item of: the tag of its group, null outside any (Toolbar.h).
struct ToolbarGroupKey {
    using Value = std::shared_ptr<const int>;
    static Value DefaultValue();
};

// SwiftUI's imageScale: the symbol's glyph size CoreUI is asked for (2 medium, the label's default; 3 large), at the font's point size.
enum class ImageScale : std::uint8_t { Medium, Large, Small };
// contentTransition(_:) for the symbols of a view: one that becomes another changes at once, or goes as SF Symbols replace each other.
enum class ContentTransition : std::uint8_t { Identity, SymbolReplace };
struct ContentTransitionKey {
    using Value = ContentTransition;
    static Value DefaultValue();
};
struct ImageScaleKey {
    using Value = ImageScale;
    static Value DefaultValue();
};
// The mutator's scalars of an image scale at regular weight.
Symbol::GlyphScalars ImageScaleScalars(ImageScale scale);

// What a glass button draws, resolved when its body runs.
// A glass button's measures in an iPhone's form, in place of the Mac's.
struct PhoneGlassButton {
    double pointSize = 17.0, symbolSize = 20.0, horizontal = 12.0, vertical = 7.0;
};

struct GlassButtonDrawing {
    std::string title;
    std::optional<std::string> systemImage;
    ButtonStyle style;
    ControlSize controlSize = ControlSize::Regular;
    MacSizeClass sizeClass = MacSizeClass::Medium;
    BorderShape shape = BorderShape::Capsule;
    InteractionState interaction = InteractionState::Idle;
    TintProminence tintProminence = TintProminence::None;
    Appearance appearance = Appearance::Light;
    Size label;                      // the label's measured size: the symbol, the spacing and the title side by side
    Size titleSize;                  // the title's measured size
    std::optional<Size> icon;        // the symbol's measured size, when there is a symbol and the measure holds it
    Symbol::GlyphScalars symbolScalars = Symbol::MediumRegularScalars; // the symbol's glyph size (imageScale) and weight
    std::optional<GlassContainerScope> container; // the GlassEffectContainer the button is in, if any
    double replace = 0.0;                         // how long the replace of its symbol by another runs at the most; 0 changes at once
    bool inBar = false;                           // ControlContext.bar is set (ToolbarView.body)
    std::shared_ptr<const int> toolbarGroup;      // the ToolbarPlatterView the button is an item of, if any
    bool platter = false;                         // not a button: a toolbar group's one glass capsule (ToolbarPlatters)
    std::shared_ptr<const struct GlassEffectDrawing> effect;   // not a button: the glass of a glassEffect (GlassEffect.h)
    std::shared_ptr<class GlassButtonMotion> motion;           // a platter's flex and glow
    std::optional<double> cornerRadius;           // the rounded rectangle's, in place of the control size's
    GlassDiffusion diffusion = GlassDiffusionKey::DefaultValue(); // the clear / tinted preference (GlassPreference.h)
    std::optional<PhoneGlassButton> phone;
    std::vector<std::string> seams;  // what the drawing rests on that is not read

    double PointSize() const { return phone ? phone->pointSize : GlassButtonLabelFontSize(controlSize); }
    double SymbolSize() const { return phone ? phone->symbolSize : PointSize(); }
    double VerticalPadding() const { return phone ? phone->vertical : GlassButtonVerticalPadding(sizeClass); }
    double MinLength() const { return phone ? phone->horizontal : GlassButtonMinLength(sizeClass, shape); }
    double IdealLength() const { return phone ? phone->horizontal : GlassButtonIdealLength(sizeClass, shape); }
};

// One piece of a drawn button, in the button's frame's coordinates (the frame's origin is the draw item's).
struct GlassButtonPart {
    enum class Kind { Glass, Fill, Stroke, Label, Symbol };
    Kind kind;
    Rect frame;                                            // the border shape's frame (the circle's centred square)
    double cornerRadius = 0.0;                             // the border shape's (BorderShapeCornerRadius)
    BorderShape shape = BorderShape::Capsule;              // the border shape the part is drawn in
    CornerStyle cornerStyle = CornerStyle::Continuous;     // its corner style
    std::optional<Color> color;                            // a fill, stroke or label colour when read; nullopt is a seam
    std::optional<Material::Recipe::GlassConfiguration> glass; // the Glass part's recipe input
    std::optional<GlassFlexSettings> flex;                 // the Glass part's interactive flex; none when disabled
};

// Button(title, action): a glass button when the environment's button style is a glass one.
struct GlassButtonView {
    std::string title;
    std::optional<std::string> systemImage;
    InteractionState interaction = InteractionState::Idle;
    Runtime::Element body() const;
    // The leaf the body is, for a view that gives it its input (ActionButton.h).
    Runtime::LeafOptions Leaf() const;
    bool operator==(const GlassButtonView&) const = default;
};

Runtime::Element Button(std::string title, InteractionState interaction = InteractionState::Idle);
Runtime::Element Button(std::string title, std::string systemImage, InteractionState interaction = InteractionState::Idle);

// The draw item kind of a glass button leaf.
inline constexpr const char* GlassButtonKind = "GlassButton";

// The size a button takes for a proposal.
Size GlassButtonSize(const GlassButtonDrawing& drawing, const Runtime::ProposedSize& proposal);

// The border shape a glass button gets on macOS from DesignLibrary's buttonBorderShape (DesignLibraryBorderShapeOf the
// environment's ButtonBorderShapeKey): capsule, circle and rounded rectangle as set; .automatic (the default) a capsule for .large
// and .extraLarge or in a bar context, else a rounded rectangle.
BorderShape GlassButtonBorderShape(ControlSize controlSize, bool inBar = false,
                                   DesignLibraryBorderShape shape = DesignLibraryBorderShape::Automatic);

// The tint prominence a style gives MacGlassButton.
TintProminence GlassButtonTintProminence(const ButtonStyle& style);

// The label's colour (MacButtonGlassForegroundStyle); every case is read (HierarchicalColors.h), so `seams` takes nothing today
// and nullopt is not returned.
std::optional<Color> GlassButtonLabelColor(const GlassButtonDrawing& drawing, std::vector<std::string>& seams);

// The parts of a placed button of size `size`.
// The parts of a placed button of size `size`; the seams the parts rest on (beyond drawing.seams) go to `seams` when given.
std::vector<GlassButtonPart> GlassButtonParts(const GlassButtonDrawing& drawing, Size size, std::vector<std::string>* seams = nullptr);

// Whether a point (in the button's frame's coordinates) is inside its content shape, the border shape (the rounded rectangle's
// radius is the control size's).
bool GlassButtonContains(BorderShape shape, Size size, Point point, ControlSize controlSize = ControlSize::Regular);

// The host side of hover and press: pointer events in, the interaction state and the action out. Hover is the border shape's (the
// content shape's path). The press is SwiftUI's button gesture (ButtonGesture.h, SwiftUICore\ButtonGesture26B131.md): it begins
// where the border shape is hit, follows the gesture view's whole bounds rectangle while the pointer is dragged (pressed inside it,
// not pressed beyond it, pressed again back in), and a release inside the bounds fires the action; a release beyond them, or a
// leave (the host's leave or cancel), fires nothing.
class ButtonTracker {
public:
    enum class Event { Move, Down, Up, Leave };
    // Feeds one event at `point` (the button's coordinates); true when the action fires. `size` is the gesture view's size.
    bool Handle(Event event, Point point, BorderShape shape, Size size, ControlSize controlSize = ControlSize::Regular,
                ButtonPointerKind pointer = ButtonPointerKind::Mouse);
    void SetEnabled(bool enabled);
    InteractionState State() const;

private:
    bool enabled_ = true;
    bool inside_ = false; // hover: the pointer is in the border shape
    ButtonGesture gesture_;
};

} // namespace Glassier::Components
