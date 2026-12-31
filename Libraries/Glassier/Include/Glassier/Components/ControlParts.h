#pragma once

// What DesignLibrary's macOS controls are drawn of (26B131; Notes: DesignLibrary\GlassSlider.md, GlassSwitch.md): MacControlFill's
// layers, the opaque knob's shadows, a part painted source-over and a glass capsule, and the layers of a list of them.
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Types.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Runtime {
struct DrawItem;
}

namespace Glassier::Components {

// A drop shadow of a fill (SwiftUI's ShadowStyle.drop(color:radius:x:y:)).
struct DropShadow {
    Color color;
    double radius;
    double x;
    double y;
    bool operator==(const DropShadow&) const = default;
};

// The opaque knob's two (GenericKnob, sub_195E4F7D4): black at 0.1, radius 2 at y 1 and radius 12 at y 3.
const std::vector<DropShadow>& KnobShadows();

// A shape cut out of a picture's layer: a sublayer filled opaque under compositingFilter destOut, in the picture's frame's coordinates.
struct ControlCut {
    Rect frame;
    double radius = 0.0;
    bool continuous = false;
    bool operator==(const ControlCut&) const = default;
};

// A part painted source-over, in body points: a capsule (or a rounded rectangle) filled with a colour at an opacity, with its shadows;
// or, with `text` or `symbol`, a line of text from the frame's top-left or an SF Symbol centred in the frame, in the colour.
struct ControlOverlay {
    Rect frame;
    double cornerRadius = 0.0;
    Color color;
    double opacity = 1.0;
    std::vector<DropShadow> shadows;
    std::string text = {};
    std::string symbol = {};
    Symbol::SymbolBundle bundle = Symbol::SymbolBundle::System;   // the catalog the symbol is asked from
    double pointSize = 13.0;
    Symbol::GlyphScalars weight = Symbol::MediumRegularScalars;   // the symbol's size and weight
    std::optional<Rect> clip = {};   // what of a fill, a text or a picture shows, in body points
    double clipRadius = 0.0;         // the clip's corner radius, at the corners of clipCorners (maskedCorners' bits)
    std::uint8_t clipCorners = 15;
    double variableValue = 1.0;      // a symbol's, its layers lit up to it
    double unlit = 0.0;              // and the opacity of its other layers, a part of the colour's
    bool semibold = false;           // a text's weight, else regular
    bool medium = false;             // a text's medium weight (not with semibold)
    std::uint8_t digits = 0;         // a text's digit variant (Text::WithDigitVariant)
    bool bold = false;               // a text's bold: .headline's .SFNS-Bold at 13, .SFNS-Bold at its size otherwise
    bool monospaced = false;         // a text in the monospaced design's regular (none of the weights then), the regular without its font's file
    std::optional<Text::TextFace> face = {};   // a text's face where the five words above do not say it, in their place
    double stroke = 0.0;             // a text's outlines at this width in points instead of the text
    LineSqueeze squeeze = {};        // a regular or bold text short of room
    bool hierarchical = false;       // a symbol's layers at their levels' opacities (symbolRenderingMode(.hierarchical))
    std::vector<SymbolChange> changes = {};   // the replaces that lead to the symbol, in its frame's middle (contentTransition(.symbolEffect(.replace)))
    bool trailing = false;           // a symbol at the frame's right edge instead of its middle
    bool mirrored = false;           // drawn from right to left: a text ends at the frame's right edge, a trailing symbol is at the left one, a symbol is its right-to-left one
    double ring = 0.0;               // a fill's border of this width instead of the fill, inside the frame; a picture shown only there
    bool continuous = false;         // a fill's corners continuous (RoundedRectangle(style: .continuous)) instead of circular
    bool plusLighter = false;        // a fill or a text blended plusLighter (compositingFilter plusL) instead of source-over
    bool plusDarker = false;         // a fill or a text blended plusDarker (compositingFilter plusD) instead of source-over
    bool lanczos = false;            // a picture's minificationFilter lanczos instead of linear
    std::uint16_t compositing = 0;   // a picture's own compositing filter (Render::Filter::Type), 0 source-over
    std::optional<std::array<float, 20>> backdropMatrix = {};   // a text (its colour opaque) that shows what is behind it through this colour matrix (a backdrop-aware vibrantColorMatrix)
    double scaleX = 1.0;             // a fill or a picture scaled horizontally about its left edge (a layer transform, anchor (0, 0.5)): its corners turn to ellipses
    double scaleY = 1.0;             // and vertically about its centre
    bool scaleFromRight = false;     // scaleX about the right edge instead (a mirrored layer's left)
    std::shared_ptr<const Image> picture = {};   // a raster stretched over the frame (an app's icon), keyed by pictureKey
    Render::Texture* texture = nullptr;          // a picture that is a texture already, in place of `picture`, keyed the same
    int textureWidth = 0, textureHeight = 0;
    Color multiply = {1.0f, 1.0f, 1.0f, 1.0f};   // a picture's contents multiplied by this colour (contentsMultiplyColor)
    std::string pictureKey = {};
    std::optional<DropShadow> silhouette = {};   // a picture's layer shadow following its alpha: colour (its alpha the shadowOpacity), radius, offset
    double rotation = 0.0;           // a symbol turned clockwise by this many radians (rotationEffect) about `pivot`, in body points
    Point pivot = {};
    double zoom = 1.0;               // a text or a symbol that does not turn, scaled about its frame's middle (scaleEffect)
    double blur = 0.0;               // and its gaussian blur's radius
    std::optional<Rect> center = {};       // a picture's contentsCenter (a unit rectangle): the cell its nine-slice stretches
    std::optional<ControlCut> cut = {};    // what a picture's layer has erased of it
    bool operator==(const ControlOverlay&) const = default;
};

// The face a part's text is in, by its face or by its words.
Text::TextFace FaceOf(const ControlOverlay& part);

// The container an item is in, the list's root placed at `origin`; none for one that is in none.
std::optional<ContainerBounds> ContainerBoundsOf(const Runtime::DrawItem& item, Point origin);
// A part that leaves the container is cut at its bounds; one inside is left as it was.
void CutPart(ControlOverlay& part, const ContainerBounds& container);

// MacControlFill's kind (its first field): 0 a plain button's, 1 the tint, 2 the tint at a twentieth, 3 a track's and a box's.
enum class ControlFillKind : std::uint8_t { Plain = 0, Tint = 1, FaintTint = 2, Hierarchical = 3 };

// One of MacControlFill's four fills, the disabled opacity in it.
struct ControlFillLayer {
    Color color;
    double opacity;
};

// The four fills of a kind, bottom first (sub_195E4541C, MacControlFill.body).
std::array<ControlFillLayer, 4> ControlFillLayers(ControlFillKind kind, InteractionState state, bool filled, Appearance appearance);

// PushButtonFill's kind for a tint prominence in a window that is active or not.
ControlFillKind PushButtonFillKind(TintProminence prominence, bool appearsActive);
// The fills that show, as parts of a frame.
void AppendControlFill(std::vector<ControlOverlay>& parts, const Rect& frame, double cornerRadius, ControlFillKind kind, InteractionState state,
                       bool filled, Appearance appearance);

// MacButtonBaseForegroundStyle: the label's colour on that fill.
Color PushButtonLabelColor(TintProminence prominence, InteractionState state, bool appearsActive, Appearance appearance);

// MacButtonDestructive's fill over its red: the red, and the state's shade over it, both at half.
Color DestructiveFillColor(const Color& red, InteractionState state, Appearance appearance);

// A colour between two as SwiftUI animates one: the premultiplied perceptual components (Color.Resolved.animatableData), t from `a` to `b`.
Color AnimatedColor(const Color& a, const Color& b, double t);
// A colour's four components as an animation moves them, and the colour of them.
std::vector<double> AnimatableColor(const Color& color);
Color ColorOfAnimatable(std::span<const double> components);

// The regular glass of a capsule at `frame` (body points), its corners as the glass button's capsule gives them to the SDF element.
GlassShape CapsuleGlass(const Rect& frame, ControlSize controlSize, Appearance appearance, double scale, Material::Recipe::GlassVariant variant);
// The glass a window stands on, from its top-left corner, its corners continuous.
GlassShape WindowGlass(Size size, double cornerRadius, Appearance appearance, double scale);

// A glass over the parts, and the part drawn over it: a knob between its two looks, the opaque one fading over the whole glass. GenericKnob
// puts the glass above and fades it in; a glass in a group of partial opacity has an empty backdrop, and how SwiftUI composes one at an
// opacity is not read (seam KnobGlassOpacity).
struct ControlGlass {
    GlassShape shape;
    std::optional<ControlOverlay> over;
    // The parts drawn over the glass after `over`, in order (a glass's content: the segmented control's labels over its selection).
    std::vector<ControlOverlay> above = {};
    // The glass's other shapes, a container's (the Dock's label: the capsule and the turned square), and its spacing.
    std::vector<GlassShape> more = {};
    std::optional<double> spacing = std::nullopt;
    double opacity = 1.0;   // the glass's layers' opacity (a label blending in or away)
};

// A part or a glass as a mirror shows it whose plane is at half of `twice`: its place and its sides, not its letters, its symbol or its picture.
void MirrorPart(ControlOverlay& part, double twice);
void MirrorGlass(GlassShape& shape, double twice);
void MirrorGlass(ControlGlass& glass, double twice);

// While one lives, the parts and the glasses appended are a control's: as it goes, they are cut at the bounds of the container the control
// is in (a scroll view, a clipped view). Every Append of a control over a draw list has one for each item.
class ContainerCut {
public:
    ContainerCut(const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>* glasses = nullptr);
    ~ContainerCut();
    ContainerCut(const ContainerCut&) = delete;
    ContainerCut& operator=(const ContainerCut&) = delete;

private:
    std::vector<ControlOverlay>& parts_;
    std::vector<ControlGlass>* glasses_;
    std::size_t first_, firstGlass_;
    std::optional<ContainerBounds> bounds_;
};

// What texts and symbols are drawn with: the system font's faces, the symbols' directory and the rasters made so far. One for every set of layers of
// a window, on its thread.
struct ControlFonts {
    std::unique_ptr<Text::FontFace> face;
    FaceFiles files;
    std::filesystem::path symbols;
    LabelRasterCache rasters{512};   // a window of controls has more texts than one component
    // Null and *error when the font cannot be read.
    static std::shared_ptr<ControlFonts> Load(const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error);
};

// The parts and then the glasses as layers under Root(), which takes `size` (points) of its parent. A layer is kept for each shadow,
// each fill and each glass by its place in the order, and for each picture, text and symbol by what it shows.
class ControlLayers {
public:
    // The font and the symbols' directory the texts and symbols are drawn with, over the context their textures live in; without them
    // none is drawn. False and *error when the font cannot be read.
    bool SetFonts(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error);
    // The same with fonts that others draw with too.
    void SetFonts(Render::Context& context, std::shared_ptr<ControlFonts> fonts);
    // Parts that are the last ones, with no glass among them, cost their comparison.
    void Update(Render::LayerContext& context, std::span<const ControlOverlay> parts, std::span<const ControlGlass> glasses, Size size, double scale);
    Render::Layer& Root() { return root_; }
    // The host's time, which the glasses with GlassOptionAdaptive keep their scheme by: such a glass resolves with the appearance its
    // backdrop's luma gives (Components::GlassAdaptation), its configuration's the environment's.
    // Without a time the option is dropped.
    void SetTime(double now) { now_ = now; }
    // The appearance the glass at `index` resolved with at the last Update, for what is drawn on it; none for a glass that does not adapt.
    std::optional<Appearance> Adapted(std::size_t index) const;
    // The luminance that glass's scheme was taken from, once one is known.
    std::optional<float> AdaptedLuminance(std::size_t index) const;
    // When an Update is wanted again for the adapting glasses alone (a settle timer).
    std::optional<double> AdaptationDue() const;
    // A glass is between its schemes: frames are wanted.
    bool Adapting() const;
    // What was made on the context goes, before the context does; SetFonts again before the next Update.
    void Release();

private:
    Render::Layer root_;
    std::vector<std::unique_ptr<Render::Layer>> parts_;
    std::vector<std::unique_ptr<GlassGroupLayer>> glass_;
    std::size_t shown_ = 0;   // the glasses of the last Update
    std::optional<double> now_;
    Render::Context* context_ = nullptr;
    std::shared_ptr<ControlFonts> fonts_;
    // What the layers show: kept while there is no glass, which has its own time.
    struct Shown {
        std::vector<ControlOverlay> parts;
        Size size;
        double scale = 0.0;
    };
    std::optional<Shown> last_;
    KeyedLayers<ContentsLayer> contents_;
    struct Clipped {
        Render::Layer clip, fill;
        std::unique_ptr<ContentsLayer> contents;
    };
    KeyedLayers<Clipped> clipped_;
    CutLayers cuts_;   // the glasses'
};

} // namespace Glassier::Components
