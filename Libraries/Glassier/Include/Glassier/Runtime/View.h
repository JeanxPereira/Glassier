#pragma once

#include <Glassier/Runtime/Accessibility.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/DrawTransform.h>
#include <Glassier/Runtime/Effects.h>
#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/ScrollBehavior.h>
#include <Glassier/Runtime/StackLayout.h>
#include <Glassier/Runtime/StateMail.h>
#include <Glassier/Runtime/Transition.h>
#include <Glassier/Text/TextFace.h>
#include <Glassier/Types.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <typeindex>
#include <tuple>
#include <typeinfo>
#include <utility>
#include <vector>

// Glassier's declarative Runtime (design, "Runtime"). Its shape is Glassier's own; what it reproduces of SwiftUI is said where
// it does.
//
// A view is a struct with `Element body()`. The Graph keeps a tree of nodes, one per element of the last description; a node's
// identity is its explicit id, else its position among its parent's children, and its type. A node owns the State its view
// declares, so state survives a rebuilt description. A state write marks its node dirty; Update runs again the body of each
// dirty node only, and diffs the new description against the old one child by child: same identity and type, the node is kept
// (with its state and its animations); otherwise a node is made, and the ones left over are removed. Environment values
// descend with the rebuild. Layout proposes, sizes and places with SwiftUI's stack negotiation; Draw gives the draw list.
//
// Transitions (Transition.h): a node made under an animated transaction below a node that already existed is inserted, reported
// willAppear then identity, and its phase value moves from -1 to 0; a node left over under an animated transaction is removed,
// reported didDisappear, kept out of layout at its last frame, drawn at its old place, and dropped when its phase value settles at
// 1. The leaves below a transitioning node carry its phase. What it draws is the view's own (Element::Transition),
// else SwiftUI's default, a fade (ShownOpacity), or the glass container's own. Scheduled runs: an action run at host time + delay inside a transaction with Animation.default, as the glass
// container's ScheduledAnimationTimer re-runs the container (GlassTransitionTiming26B131.md); the timer's own clock and start are
// not read (seam ScheduledAnimationTimer), the Graph's clock is the sum of Advance.
//
// Preferences go up: a view writes a key's value, the views around it see their children's values reduced in order, and OnPreferenceChange hands
// the value to an action after the layout. A GeometryReader's content is described while the tree is placed, when its size is known.
//
// Limits (design): no fine-grained dependency graph (an environment value that changes re-runs every body below it).
// Open seams: PreferenceValueContent (overlayPreferenceValue, backgroundPreferenceValue and the anchors in a preference have no caller),
// FittingTransition (whether a ViewThatFits that changes its choice moves from one to the other; here it changes at once),
// HostingRootPlacement (the root is placed at the origin with the available size as its proposal; how NSHostingView places content of another size is not read).
namespace Glassier::Platform {
struct FileKind;
}
namespace Glassier::Components {
struct ButtonStyle;
struct Glass;
struct ButtonBorderShape;
struct AlertButton;
struct PresentationDetent;
struct SearchSuggestion;
enum class SearchScopeActivation : std::uint8_t;
struct WindowTab;
struct WindowTabOptions;
struct MenuItem;
struct WindowToolbarItem;
struct SheetToolbarItems;
struct ToolbarCustomization;
struct PrintDocument;
struct SwipeAction;
class Path;
enum class ControlSize : std::uint8_t;
enum class ImageScale : std::uint8_t;
enum class ContentTransition : std::uint8_t;
enum class TextAlignment : std::uint8_t;
enum class TextCase : std::uint8_t;
enum class LabelStyle : std::uint8_t;
enum class FillMaterial : std::uint8_t;
enum class HierarchicalLevel : std::uint8_t;
enum class DynamicTypeSize : std::uint8_t;
enum class TitleDisplayMode : std::uint8_t;
struct Font;
} // namespace Glassier::Components

namespace Glassier::Runtime {

class Element;
class Graph;
struct LaidView;

namespace Detail {
class Node;

struct StateBoxBase {
    virtual ~StateBoxBase() = default;
    Node* owner = nullptr;
    std::shared_ptr<StateMail> mail;   // its Graph's
};

template <class T>
struct StateBox : StateBoxBase {
    explicit StateBox(T v) : value(std::move(v)) {}
    T value;
};

// The node a view value is being copied into, and the bytes it occupies: a State constructed inside them binds to the node's
// slot at its offset.
struct BindRange {
    Node* node = nullptr;
    const std::byte* begin = nullptr;
    const std::byte* end = nullptr;
};

const BindRange* CurrentBind();
void SetBind(const BindRange* range);
std::shared_ptr<StateBoxBase> Slot(Node* node, std::size_t offset);
void SetSlot(Node* node, std::size_t offset, std::shared_ptr<StateBoxBase> box);
void StateChanged(Node* node);

//@own: a box's value on its Graph's thread, its node dirty
template <class T>
void WriteBox(StateBox<T>& box, T value) {
    box.value = std::move(value);
    StateChanged(box.owner);
}

struct ViewInstance {
    virtual ~ViewInstance() = default;
    virtual Element Body() = 0;
};

class ElementModel {
public:
    enum class Kind { Composite, Stack, Leaf, Priority, Environment, Layout, Effect, Geometry, Preference, Lazy, Listener, ScrollReader, Responder, Matched };
    virtual ~ElementModel() = default;
    virtual Kind GetKind() const = 0;
    virtual std::type_index Type() const = 0;
};

class CompositeModel : public ElementModel {
public:
    Kind GetKind() const override { return Kind::Composite; }
    // Copies the view into storage of the node, binding its State members to the node's slots.
    virtual std::unique_ptr<ViewInstance> Instantiate(Node* node) const = 0;
    // Whether `stored` holds a view equal to this one (false when the view type has no ==).
    virtual bool SameView(const ViewInstance& stored) const = 0;
};

struct BindBegin {
    //@own: opens the bind range over the instance being constructed
    BindBegin(Node* node, const void* self, std::size_t size) {
        range.node = node;
        range.begin = static_cast<const std::byte*>(self);
        range.end = range.begin + size;
        previous = CurrentBind();
        SetBind(&range);
    }
    BindRange range;
    const BindRange* previous;
};

struct BindEnd {
    //@own: closes the bind range once the view is constructed
    explicit BindEnd(const BindBegin& begin) { SetBind(begin.previous); }
};

template <class V>
struct InstanceOf final : ViewInstance {
    //@own: the view, copied with its State members bound to `node`
    InstanceOf(const V& v, Node* node) : begin(node, this, sizeof(*this)), view(v), end(begin) {}
    //@own: the view's body
    Element Body() override;
    BindBegin begin;
    V view;
    BindEnd end;
};

template <class V>
class CompositeModelOf final : public CompositeModel {
public:
    //@own: holds the view value
    explicit CompositeModelOf(V view) : view_(std::move(view)) {}
    //@own: the view's type is the node's type
    std::type_index Type() const override { return typeid(V); }
    //@own: see CompositeModel
    std::unique_ptr<ViewInstance> Instantiate(Node* node) const override { return std::make_unique<InstanceOf<V>>(view_, node); }
    //@own: see CompositeModel
    bool SameView(const ViewInstance& stored) const override {
        if constexpr (std::equality_comparable<V>) {
            return static_cast<const InstanceOf<V>&>(stored).view == view_;
        } else {
            return false;
        }
    }

private:
    V view_;
};

} // namespace Detail

// A value the Graph keeps for a view, across descriptions. The first description's value is the initial one; later
// descriptions' values are ignored once the node exists.
template <class T>
class State {
public:
    //@own: an unbound state with its initial value
    State(T initial) : initial_(std::move(initial)) {}
    // A bound State is copied without a read of its value, so that a thread may copy what it was given.
    //@own: a copy made into a node's storage binds to the node's slot at its offset; any other copy shares the source's value
    State(const State& other) : initial_(other.initial_) { Bind(other); }
    State& operator=(const State&) = delete;

    //@own: the current value
    const T& Get() const { return box_ ? box_->value : *initial_; }
    const T& operator*() const { return Get(); }
    const T* operator->() const { return &Get(); }

    // Any thread may write, as SwiftUI's State allows; only the Graph's own (the window's) may read. A write on another is made at the next
    // Update, which the Graph's host is asked for, and is dropped when the Graph has gone.
    //@own: a write marks the owning node dirty, in the current transaction; a write through a const State, as SwiftUI's nonmutating set
    void Set(T value) const {
        if (!box_) {
            initial_ = std::move(value);
        } else if (!box_->mail || box_->mail->Owned()) {
            if (box_->mail) box_->mail->Forget(box_.get());
            Detail::WriteBox(*box_, std::move(value));
        } else {
            box_->mail->Post(box_, [box = box_.get(), value = std::move(value)] { Detail::WriteBox(*box, value); }, true);
        }
    }
    // The value changed in place by `change(T&)`: how a thread that may not read it adds to it. It runs on the Graph's thread, after the
    // writes made before it.
    //@own: a read and a write in one
    template <class F>
    void Update(F change) const {
        if (!box_) {
            change(*initial_);
        } else if (!box_->mail || (box_->mail->Owned() && !box_->mail->WaitsFor(box_.get()))) {
            change(box_->value);
            Detail::StateChanged(box_->owner);
        } else {
            box_->mail->Post(box_, [box = box_.get(), change = std::move(change)]() mutable {
                change(box->value);
                Detail::StateChanged(box->owner);
            }, false);
        }
    }
    State& operator=(T value) {
        Set(std::move(value));
        return *this;
    }
    const State& operator=(T value) const {
        Set(std::move(value));
        return *this;
    }
    //@own: a read and a write of the sum
    template <class U>
    const State& operator+=(const U& delta) const {
        Update([delta](T& value) { value = value + delta; });
        return *this;
    }
    //@own: a read and a write of the difference
    template <class U>
    const State& operator-=(const U& delta) const {
        Update([delta](T& value) { value = value - delta; });
        return *this;
    }

private:
    //@own: see the copy constructor
    void Bind(const State& other) {
        const Detail::BindRange* range = Detail::CurrentBind();
        const auto* self = reinterpret_cast<const std::byte*>(this);
        if (range && self >= range->begin && self < range->end) {
            const auto offset = static_cast<std::size_t>(self - range->begin);
            auto slot = std::dynamic_pointer_cast<Detail::StateBox<T>>(Detail::Slot(range->node, offset));
            if (!slot) {
                slot = std::make_shared<Detail::StateBox<T>>(other.Get());
                slot->owner = range->node;
                Detail::SetSlot(range->node, offset, slot);
            }
            box_ = std::move(slot);
            initial_.reset();
        } else {
            box_ = other.box_;
        }
    }

    mutable std::optional<T> initial_;   // of one that is not bound
    std::shared_ptr<Detail::StateBox<T>> box_;
};

// A read and a write of a value somewhere else: SwiftUI's Binding, `$state`. A State converts to one sharing its box, so a control
// takes `Switch(on)` for `Switch(isOn: $on)`. Copying a Binding copies the reference, never the value.
template <class T>
class Binding {
public:
    //@own: the State's value, its box shared
    Binding(const State<T>& state) {
        auto held = std::make_shared<const State<T>>(state);
        get_ = [held] { return held->Get(); };
        set_ = [held](T value) { held->Set(std::move(value)); };
    }
    //@own: a binding of the caller's reading and writing
    Binding(std::function<T()> get, std::function<void(T)> set) : get_(std::move(get)), set_(std::move(set)) {}
    //@own: Binding.constant(_:): a value that ignores writes
    static Binding Constant(T value) {
        return Binding([value] { return value; }, [](T) {});
    }

    //@own: the current value
    T Get() const { return get_(); }
    T operator*() const { return Get(); }
    //@own: writes the value
    void Set(T value) const { set_(std::move(value)); }
    const Binding& operator=(T value) const {
        Set(std::move(value));
        return *this;
    }
    //@own: the write as an action, for a control that takes one
    std::function<void(T)> Setter() const { return set_; }

private:
    std::function<T()> get_;
    std::function<void(T)> set_;
};

// What of its source's frame a view with matchedGeometryEffect takes, and the point of each that is brought together.
enum class MatchedGeometryProperties : std::uint8_t { Position = 1, Size = 2, Frame = 3 };
struct MatchedGeometryOptions {
    MatchedGeometryProperties properties = MatchedGeometryProperties::Frame;
    UnitPoint anchor = {};
    bool isSource = true;
};

// frame(width:height:alignment:) by name: `.Frame({.width = 220})`.
struct FrameOptions {
    std::optional<double> width = std::nullopt, height = std::nullopt;
    Alignment alignment = {};
};

// Environment values: each key a type with `using Value = ...;` and `static Value DefaultValue();`; Value needs ==.
class EnvironmentValues {
public:
    //@own: a key's value, else its default
    template <class K>
    typename K::Value Get() const {
        auto it = entries_.find(typeid(K));
        if (it == entries_.end()) return K::DefaultValue();
        return *static_cast<const typename K::Value*>(it->second.value.get());
    }

    //@own: sets a key's value
    template <class K>
    void Set(typename K::Value value) {
        using V = typename K::Value;
        entries_[typeid(K)] = Entry{std::make_shared<V>(std::move(value)), [](const void* a, const void* b) {
                                        return *static_cast<const V*>(a) == *static_cast<const V*>(b);
                                    }};
    }

    bool operator==(const EnvironmentValues& other) const;

private:
    struct Entry {
        std::shared_ptr<const void> value;
        bool (*equal)(const void*, const void*);
    };
    std::map<std::type_index, Entry> entries_;
};

// EnvironmentValues.layoutDirection.
struct LayoutDirectionKey {
    using Value = LayoutDirection;
    //@own: left to right unless set
    static Value DefaultValue() { return LayoutDirection::LeftToRight; }
};

// EnvironmentValues.tint: the accent of the view and of those in it; none for the program's.
struct TintKey {
    using Value = std::optional<Color>;
    //@own: the program's unless set
    static Value DefaultValue() { return std::nullopt; }
};

// The safe area's insets: what lies over the edges of the view (a window's toolbar). A scroll view adds them to its margins.
struct SafeAreaInsetsKey {
    using Value = EdgeInsets;
    //@own: nothing over the view unless its host says so
    static Value DefaultValue() { return {}; }
};

// How much lies over the top edge of a tree whose views are laid out below it (a column of a window under its toolbar): a scroll view that
// begins right under it goes up to the edge, its content scrolling behind. 0 where nothing does. A host that gives SafeAreaInsetsKey instead
// lays its scroll view out over the whole.
struct UnderTopBarKey {
    using Value = double;
    //@own: nothing over the tree unless its host says so
    static Value DefaultValue() { return 0.0; }
};

namespace Detail {
const EnvironmentValues& CurrentEnvironment();
} // namespace Detail

// The value of an environment key for the view whose body is running.
//@own: reads the environment of the node whose body runs
template <class K>
typename K::Value Env() {
    return Detail::CurrentEnvironment().Get<K>();
}

// A drawable leaf: its sizing, and what it draws. `values` are animated with the node's frame.
struct LeafOptions {
    std::string kind;
    std::function<Size(const ProposedSize&)> sizing;
    std::vector<double> values;
    std::shared_ptr<const void> payload;
    std::shared_ptr<InputHandler> input = {};   // what takes the pointer and the keys (Input.h), none for a leaf that takes neither
    // The leaf's explicit alignment guides at its size (a Text's first text baseline); none: every guide is its default.
    std::function<std::optional<double>(AlignmentKey, Size)> explicitAlignment = {};
    AccessibilityDescribe describe = nullptr;   // what the leaf is to a screen reader; none for one that only decorates
    bool mirrors = true;                        // whether from right to left it is drawn and pressed as its own mirror image (not its letters)
    std::function<bool(Size)> cuts = {};        // whether at that size its text ends before its end, where no line limit asks for it (Inspect.h)
};

namespace Detail {

// A preference key's operations without its type: a value is a T of the key behind a pointer.
struct PreferenceOps {
    std::type_index key;
    std::shared_ptr<void> (*initial)();                    // the key's default value
    std::shared_ptr<void> (*copy)(const void*);
    void (*reduce)(void*, const void*);
    bool (*equal)(const void*, const void*);
    //@own: the operations of a key
    template <class K>
    static PreferenceOps Of() {
        using V = typename K::Value;
        return {typeid(K), []() -> std::shared_ptr<void> { return std::make_shared<V>(K::DefaultValue()); },
                [](const void* v) -> std::shared_ptr<void> { return std::make_shared<V>(*static_cast<const V*>(v)); },
                [](void* v, const void* next) { K::Reduce(*static_cast<V*>(v), *static_cast<const V*>(next)); },
                [](const void* a, const void* b) { return *static_cast<const V*>(a) == *static_cast<const V*>(b); }};
    }
};

} // namespace Detail

namespace Detail {

// What a modifier is told of the life of the view it is on.
struct Listener {
    std::function<void()> appeared = {}, disappeared = {};
    // onChange: the value of this description, and what is told when it is another than the last one's.
    std::type_index type = typeid(void);
    std::shared_ptr<const void> value = {};
    bool (*equal)(const void*, const void*) = nullptr;
    std::function<void(const void*, const void*)> changed = {};
    bool initial = false;
    // animation(_:value:): what the view goes with in an update where the value is another.
    std::optional<Runtime::Animation> animation = {};
    // Asked at each turn of the clock from the description on, with the time, while it answers that it wants the next one too.
    std::function<bool(double)> frame = {};
    // onScrollVisibilityChange(threshold:_:): how much of the view shows in its scroll view.
    std::function<void(bool)> visible = {};
    double threshold = 0.5;
    bool scrollTargets = false;   // scrollTargetLayout()
};

} // namespace Detail



template <class V>
class KeyframeTrack;
class GeometryProxy;

// A description: one view, stack, leaf or modifier, with its explicit id.
// How rotation3DEffect turns a view: the axis, the point it goes through and how far in front of the view that is.
struct Rotation3DOptions {
    double x = 0.0, y = 1.0, z = 0.0;
    UnitPoint anchor = {};
    double anchorZ = 0.0;
    double perspective = 1.0;
};

class Element {
public:
    //@own: a view of the caller's type (a struct with `Element body()`)
    template <class V>
        requires(!std::same_as<std::remove_cvref_t<V>, Element>) && requires(V v) {
            { v.body() } -> std::convertible_to<Element>;
        }
    Element(V view) : model_(std::make_shared<Detail::CompositeModelOf<V>>(std::move(view))) {}

    explicit Element(std::shared_ptr<const Detail::ElementModel> model) : model_(std::move(model)) {}

    // An explicit identity, in place of the position among its siblings.
    Element Id(std::string id) &&;
    // layoutPriority(_:).
    Element LayoutPriority(double priority) &&;
    // environment(_:_:): `value` for this element and below.
    template <class K>
    Element Environment(typename K::Value value) &&;
    // glassEffect(_:in:): the view on Liquid Glass as large as it is, a capsule unless another shape is said (defined in Components). Room between the
    // two is the view's own, with Padding.
    Element GlassEffect() &&;
    Element GlassEffect(const Components::Glass& glass) &&;
    Element GlassEffect(const Components::Glass& glass, const Components::ButtonBorderShape& shape) &&;
    // glassEffectID(_:in:): the glass items below take this explicit id in the namespace.
    Element GlassEffectID(std::string id, NamespaceID ns) &&;
    // glassEffectUnion(id:namespace:): the glass items below join the union of this id in the namespace.
    Element GlassEffectUnion(std::string id, NamespaceID ns) &&;
    // glassEffectTransition(_:): the glass items below take this transition.
    Element GlassEffectTransition(Glassier::Runtime::GlassEffectTransition transition) &&;
    // padding(_:) with EdgeInsets, padding(_:) with one length, padding(_:_:) with edges and a length (nil: EnvironmentValues.defaultPadding).
    Element Padding(EdgeInsets insets) &&;
    Element Padding(double length) &&;
    Element Padding(EdgeSet edges, std::optional<double> length = std::nullopt) &&;
    // frame(width:height:alignment:).
    Element Frame(std::optional<double> width, std::optional<double> height, Alignment alignment = {}) &&;
    // frame(minWidth:idealWidth:maxWidth:minHeight:idealHeight:maxHeight:alignment:).
    Element Frame(FlexFrameOptions options) &&;
    Element Frame(FrameOptions options) &&;
    // .fixedSize(horizontal:vertical:).
    Element FixedSize(bool horizontal, bool vertical) &&;
    // overlay(alignment:content:) and background(alignment:content:).
    Element Overlay(Element secondary, Alignment alignment = {}) &&;
    Element Background(Element secondary, Alignment alignment = {}) &&;
    // background(_:in:): a material behind the view (Components/MaterialFill.h), what is under it blurred through a tone, over its whole frame or in a shape.
    Element Background(Components::FillMaterial material) &&;
    Element Background(Components::FillMaterial material, const Components::ButtonBorderShape& shape) &&;
    // offset(x:y:).
    Element Offset(double x, double y) &&;
    // position(x:y:): the element's centre at a point of the room it is offered, all of which it takes.
    Element Position(double x, double y) &&;
    // alignmentGuide(_:computeValue:): the element's guide is what `compute` answers, wherever a container aligns by it.
    Element AlignmentGuide(VerticalAlignment guide, std::function<double(const ViewDimensions&)> compute) &&;
    Element AlignmentGuide(HorizontalAlignment guide, std::function<double(const ViewDimensions&)> compute) &&;
    // containerRelativeFrame(_:alignment:), (_:count:span:spacing:alignment:) and (_:alignment:_:): as long as the window, or as what the scroll
    // view around shows, or a part of it.
    Element ContainerRelativeFrame(ContainerRelativeOptions options) &&;
    // gridCellColumns(_:): a Grid's cell over that many columns. gridCellAnchor(_:): where it is in its room. gridColumnAlignment(_:): how the
    // cells of its column line up. gridCellUnsizedAxes(_:): the axes on which it is offered no more than the other cells take.
    Element GridCellColumns(int count) &&;
    Element GridCellAnchor(UnitPoint anchor) &&;
    Element GridColumnAlignment(HorizontalAlignment alignment) &&;
    Element GridCellUnsizedAxes(bool horizontal, bool vertical) &&;
    // opacity(_:): what the element draws at that part of its own; its layout is the same (_OpacityEffect). It moves with the transaction's
    // animation, as a leaf's values do.
    Element Opacity(double opacity) &&;
    // blur(radius:): what each leaf of the element draws, out of focus by a radius in points; its layout is the same, and what cuts the element
    // cuts it blurred. It moves with the transaction's animation. Open seam: BlurOfOne (the element is not blurred as one picture, which shows
    // where its leaves overlap).
    Element Blur(double radius) &&;
    // scaleEffect(_:anchor:) and rotationEffect(_:anchor:): what the element draws scaled, or turned clockwise by degrees, about a point of its
    // own; its layout is the same, and the pointer meets it where it is drawn. They move with the transaction's animation. Open seams:
    // ScaledTextRaster (a text is drawn at its size and its picture scaled), TransformedScroll (a scroll view in one has the wheel where it was
    // laid out), NestedTransformClip (of the clips between two of them only the outermost's cut).
    Element ScaleEffect(double scale, UnitPoint anchor = {}) &&;
    Element ScaleEffect(double x, double y, UnitPoint anchor = {}) &&;
    Element RotationEffect(double degrees, UnitPoint anchor = {}) &&;
    // rotation3DEffect(_:axis:anchor:anchorZ:perspective:): turned by degrees about an axis (x to the right, y down, z towards the eye) through a point of
    // its own, and seen from as far away as its longer side over `perspective`; 0 for a view without any. Seam: RotatedText (ScaledTextRaster).
    Element Rotation3DEffect(double degrees, Rotation3DOptions options) &&;
    // shadow(color:radius:x:y:): the shadow of what each leaf draws; `radius` is the deviation of its blur in points.
    Element Shadow(const Color& color, double radius, double x = 0.0, double y = 0.0) &&;
    // saturation(_:), grayscale(_:), brightness(_:), contrast(_:), hueRotation(_:) by degrees, colorInvert() and colorMultiply(_:): the colours of what the
    // element draws, filtered; the innermost filter is the first. They move with the transaction's animation.
    Element Saturation(double amount) &&;
    Element Grayscale(double amount) &&;
    Element Brightness(double amount) &&;
    Element Contrast(double amount) &&;
    Element HueRotation(double degrees) &&;
    Element ColorInvert() &&;
    Element ColorMultiply(const Color& color) &&;
    // blendMode(_:): how each leaf meets what is behind it, up to the nearest group around.
    Element BlendMode(Runtime::BlendMode mode) &&;
    // compositingGroup(): the element as one picture for the opacity, the shadow, the filters and the blend mode outside it, in place of leaf by leaf.
    Element CompositingGroup() &&;
    // mask(alignment:_:): the element where the mask draws, by as much as its opacity there. The mask is laid out in the element's size, and is not met by the
    // pointer.
    Element Mask(Element mask, Alignment alignment = {}) &&;
    // backgroundExtensionEffect(): the element cut at its bounds and, where they meet the safe area's, carried on under what lies over it (a sidebar, a toolbar)
    // by its own reflection, more out of focus the further it goes. Its layout is the same, and the pointer does not meet what is beyond.
    Element BackgroundExtensionEffect() &&;
    // zIndex(_:): among the views of the same container, one with a greater value is drawn over the others and has the pointer before them;
    // those of the same value go in their order. Without one, 0.
    Element ZIndex(double value) &&;
    // transition(_:): how the view comes and goes when a change made with an animation brings it into its container or takes it out; without one it
    // fades. One that is brought back while it goes turns around.
    Element Transition(Runtime::Transition transition) &&;
    // clipped(), and clipShape(RoundedRectangle(cornerRadius:)) with a radius: what the element draws cut at its bounds.
    Element Clipped(double cornerRadius = 0.0) &&;
    // clipShape(_:style:): cut to a capsule, a circle in the middle or corners of a radius, or to the outline a function gives for its size (defined in
    // Components).
    Element ClipShape(const Components::ButtonBorderShape& shape) &&;
    Element ClipShape(std::function<Components::Path(Size)> outline) &&;
    // border(_:width:): a line inside its bounds, over it.
    Element Border(const Color& color, double width = 1.0) &&;
    // safeAreaInset(edge:alignment:spacing:content:): the inset at the edge and the element in what it leaves; a scroll view there goes under it.
    Element SafeAreaInset(Edge edge, Element inset, std::optional<double> spacing = std::nullopt) &&;
    Element SafeAreaInset(Edge edge, HorizontalAlignment alignment, Element inset, std::optional<double> spacing = std::nullopt) &&;
    Element SafeAreaInset(Edge edge, VerticalAlignment alignment, Element inset, std::optional<double> spacing = std::nullopt) &&;
    // safeAreaBar(edge:alignment:spacing:content:) on the top or the bottom edge.
    Element SafeAreaBar(bool top, Element bar, HorizontalAlignment alignment = HorizontalAlignment::Center, std::optional<double> spacing = std::nullopt) &&;

    // aspectRatio(_:contentMode:): nil keeps the element's own ratio. ScaledToFit() and ScaledToFill() are the two modes with nil.
    Element AspectRatio(std::optional<double> ratio, ContentMode mode) &&;
    Element ScaledToFit() &&;
    Element ScaledToFill() &&;
    // preference(key:value:): the key's value for the views around, in place of what the views below write.
    template <class K>
    Element Preference(typename K::Value value) &&;
    // transformPreference(_:_:): the value from below (the default without one), changed.
    template <class K>
    Element TransformPreference(std::function<void(typename K::Value&)> transform) &&;
    // onPreferenceChange(_:perform:): the value from below, after a layout, the first time and when it changes; at most twice an update.
    template <class K>
    Element OnPreferenceChange(std::function<void(const typename K::Value&)> action) &&;

    // onAppear(perform:): once, after the layout that brought the view in. onDisappear(perform:): once the view has gone, at the end of its
    // transition. A row of a lazy stack comes and goes as it is scrolled.
    Element OnAppear(std::function<void()> action) &&;
    Element OnDisappear(std::function<void()> action) &&;
    // matchedGeometryEffect(id:in:properties:anchor:isSource:): the views of one id in a namespace share a frame, that of the newest one of them that
    // is a source; the others are put there and keep the room they have in their own layout. Where one comes in an animated change as another goes,
    // it starts from where that one is.
    // Open seams: MatchedRelayout (what is between the two frames is not laid out again), MatchedClip (the form with a clip shape).
    Element MatchedGeometryEffect(std::string id, NamespaceID ns, MatchedGeometryOptions options = {}) &&;
    // onGeometryChange(for:of:action:): `of` answers a value of the view's GeometryProxy, and the action is told each one that is another than the last.
    template <class F, class A>
    Element OnGeometryChange(F of, A action) &&;
    // scrollTransition(topLeading:bottomTrailing:axis:transition:): how the view is drawn as it comes into what its scroll view shows and leaves it, by
    // the phase; no layout and no body is run for it.
    Element ScrollTransition(std::function<Runtime::VisualEffect(ScrollTransitionPhase)> effect, ScrollTransitionOptions options = {}) &&;
    // visualEffect(_:): how the view is drawn by where it is, asked again as it is scrolled.
    Element VisualEffect(std::function<Runtime::VisualEffect(const GeometryProxy&)> effect) &&;
    // onScrollVisibilityChange(threshold:_:): when more of the view than the threshold, 0 to 1, begins or ceases to show in its scroll view, and once at first.
    Element OnScrollVisibilityChange(std::function<void(bool)> action, double threshold = 0.5) &&;
    // scrollTargetLayout(): the views of this stack are the ones a ScrollTargetBehavior::ViewAligned stops at and a ScrollPosition tells.
    Element ScrollTargetLayout(bool enabled = true) &&;
    // The scroll views in the view (Components/ScrollContainer.h, where they are defined). scrollTargetBehavior(_:); scrollIndicators(_:axes:);
    // scrollDisabled(_:), which stops the person's scrolling and not the program's; scrollBounceBehavior(_:axes:).
    Element ScrollTargetBehavior(Runtime::ScrollTargetBehavior behavior) &&;
    Element ScrollIndicators(ScrollIndicatorVisibility visibility, bool horizontal = true, bool vertical = true) &&;
    Element ScrollDisabled(bool disabled = true) &&;
    Element ScrollBounceBehavior(Runtime::ScrollBounceBehavior behavior, bool horizontal = false, bool vertical = true) &&;
    // contentMargins(_:_:for:) of the scroll view, past those it has of its own.
    Element ContentMargins(EdgeSet edges, double length, ContentMarginPlacement placement = ContentMarginPlacement::Automatic) &&;
    // scrollPosition(id:anchor:) of the scroll view: the id of the target that is nearest to the anchor of what shows, written as the person scrolls, and
    // one that is written to it is scrolled to.
    Element ScrollPosition(Binding<std::optional<std::string>> id, std::optional<UnitPoint> anchor = std::nullopt) &&;
    // onScrollGeometryChange(for:of:action:) of the scroll view: `of` answers a value of its ScrollGeometry, and the action has the last one and the new.
    template <class F, class A>
    Element OnScrollGeometryChange(F of, A action) &&;
    // refreshable(action:): an iPhone's scroll view pulled down runs it, and shows that it waits until `done` is called, on the window's thread. A Mac's is
    // left as it is.
    Element Refreshable(std::function<void(std::function<void()> done)> action) &&;
    // onScrollPhaseChange(_:) of the scroll view.
    Element OnScrollPhaseChange(std::function<void(ScrollMotion from, ScrollMotion to)> action) &&;
    // ignoresSafeArea(edges:): over what insets the safe area too, a window's toolbar, at the edges where the view meets it.
    Element IgnoresSafeArea(EdgeSet edges = EdgeSet::All) &&;
    // onChange(of:initial:_:): the old value and the new one, after the layout that brought another value; with `initial`, the first one too, twice
    // the same. The action takes both, or neither.
    template <class T, class F>
    Element OnChange(T value, F action, bool initial = false) &&;
    // animation(_:value:): every change the view makes in an update where the value is another than before goes with this animation, over
    // the one the change was made with; Animation::None() stops it from moving. A change that disables animations keeps to that.
    template <class T>
    Element Animation(Runtime::Animation animation, T value) &&;
    // phaseAnimator(_:trigger:content:animation:) and keyframeAnimator(initialValue:trigger:content:keyframes:): PhaseAnimator and
    // KeyframeAnimator (Runtime/Animators.h, where they are defined) with this view handed to the content, before the phase or the value.
    template <class P, class... More>
    Element PhaseAnimator(std::vector<P> phases, More... more) &&;
    template <class V, class C>
    Element KeyframeAnimator(V initial, C content, std::vector<KeyframeTrack<std::type_identity_t<V>>> tracks, bool repeating = true) &&;
    template <class V, class T, class C>
    Element KeyframeAnimator(V initial, T trigger, C content, std::vector<KeyframeTrack<std::type_identity_t<V>>> tracks) &&;

    // gesture(_:), highPriorityGesture(_:) and simultaneousGesture(_:) (Gesture.h). A view is hit where what it draws is; ContentShape, contentShape(
    // Rectangle()), makes it its whole frame.
    Element Gesture(Runtime::Gesture gesture) &&;
    Element Gesture(TransformGesture gesture) &&;
    Element HighPriorityGesture(Runtime::Gesture gesture) &&;
    Element SimultaneousGesture(Runtime::Gesture gesture) &&;
    // onTapGesture(count:perform:) and onLongPressGesture(minimumDuration:maximumDistance:perform:onPressingChanged:).
    Element OnTapGesture(std::function<void()> action, int count = 1) &&;
    Element OnLongPressGesture(std::function<void()> action, LongPressOptions options = {}, std::function<void(bool)> pressing = {}) &&;
    // onHover(perform:): when the pointer comes over the view and when it goes. onContinuousHover(perform:): where it is there, none once it has gone.
    Element OnHover(std::function<void(bool)> action) &&;
    Element OnContinuousHover(std::function<void(std::optional<Point>)> action) &&;
    Element ContentShape() &&;
    // focusable(_:): the view may have the focus as a control has it: a press on it gives it, and Tab stops there. The ring goes around its frame.
    Element Focusable(bool focusable = true) &&;
    // focused(_:): true while the view, or one in it, has the focus. True gives it to the first view in it that takes it, false takes it away.
    Element Focused(Binding<bool> focused) &&;
    // focusEffectDisabled(_:): no ring around the view, nor around one in it, while it has the focus.
    Element FocusEffectDisabled(bool disabled = true) &&;
    // onKeyPress(_:action:) and onKeyPress(phases:action:): a key pressed or repeated while the view, or one in it, has the focus and has left
    // the key; the innermost view is asked first. True when the key was taken. It goes outside Focusable.
    Element OnKeyPress(Key key, std::function<bool()> action) &&;
    Element OnKeyPress(std::function<bool(const KeyPress&)> action) &&;
    // keyboardShortcut(_:): the keys do what a press on the control in the view does, whoever has the focus; the window's first enabled one that
    // has them. With none they do nothing.
    Element KeyboardShortcut(Runtime::KeyboardShortcut shortcut) &&;
    Element KeyboardShortcut(std::optional<Runtime::KeyboardShortcut> shortcut) &&;
    Element KeyboardShortcut(Key key, KeyModifiers modifiers = Command) &&;
    // The shortcut of a command of the program's (KeyBindings.h), which the person may have changed.
    Element KeyCommand(std::string id) &&;
    // What the keys do, for a view with no control; they are live while it is in the window.
    Element OnKeyboardShortcut(Runtime::KeyboardShortcut shortcut, std::function<void()> action) &&;
    Element OnKeyCommand(std::string id, std::function<void()> action) &&;
    // allowsHitTesting(_:): whether the pointer meets the view at all.
    Element AllowsHitTesting(bool hits) &&;
    // findNavigator(isPresented:): the find bar of the text editors in the view, open while the value is true (Components/FindNavigator.h).
    // findDisabled(_:) and replaceDisabled(_:): editors without the bar, or with one that only finds.
    Element FindNavigator(Binding<bool> shown) &&;
    Element FindDisabled(bool disabled = true) &&;
    Element ReplaceDisabled(bool disabled = true) &&;
    // help(_:): the text of the tool tip over the view.
    Element Help(std::string text) &&;
    // textSelection(_:): the texts in the view are selected with the pointer and copied; each by itself.
    Element TextSelection(bool enabled = true) &&;
    // contextMenu(menuItems:): the menu of a press of the other button over the view (defined in Components).
    Element ContextMenu(std::vector<Components::MenuItem> items) &&;
    Element ContextMenu(std::function<std::vector<Components::MenuItem>()> items) &&;
    // The same, told where in the view the press is and the view's size.
    Element ContextMenu(std::function<std::vector<Components::MenuItem>(Point, Size)> items) &&;
    // draggable(_:): a press on the view that moves takes `value` along, a copy of the view under the pointer: a std::string or a
    // std::filesystem::path to any program, another type inside this one. The second form is asked as the drag begins.
    template <class T>
        requires(!std::invocable<T>)
    Element Draggable(T value) && {
        if constexpr (std::convertible_to<T, std::string>) return std::move(*this).Draggable(std::function([value = std::string(std::move(value))] { return Runtime::Carrying(value); }));
        else return std::move(*this).Draggable(std::function([value = std::move(value)] { return Runtime::Carrying(value); }));
    }
    Element Draggable(std::function<Transfer()> carries) &&;
    // dropDestination(for:action:isTargeted:): the drags of T that are let go over the view, and where in it; `targeted` while one is over it.
    template <class T, class F>
    Element DropDestination(F action, std::function<void(bool)> targeted = {}) && {
        return std::move(*this).DropsOf(Carries<T>, [action = std::move(action)](const Transfer& transfer, Point at) mutable -> bool { return action(Carried<T>(transfer), at); }, std::move(targeted));
    }
    // The same for a drag of any kind that `accepts` takes.
    Element DropsOf(std::function<bool(const Transfer&)> accepts, std::function<bool(const Transfer&, Point)> dropped, std::function<void(bool)> targeted = {}) &&;
    // onDrop(of:delegate:): the same, told of each move of the drag over the view.
    Element OnDrop(DropDelegate delegate) &&;
    // What a screen reader is told of the view (Accessibility.h). accessibilityLabel(_:), accessibilityValue(_:), accessibilityHint(_:) and
    // accessibilityIdentifier(_:): what it is called, what it is at, what it does, and a name for the program's own tests.
    Element AccessibilityLabel(std::string label) &&;
    Element AccessibilityValue(std::string value) &&;
    Element AccessibilityHint(std::string hint) &&;
    Element AccessibilityIdentifier(std::string identifier) &&;
    // accessibilityHidden(_:): the view and all in it are passed over.
    Element AccessibilityHidden(bool hidden = true) &&;
    Element AccessibilityAddTraits(AccessibilityTraits traits) &&;
    Element AccessibilityRemoveTraits(AccessibilityTraits traits) &&;
    // accessibilityElement(children:): the view as one element.
    Element AccessibilityElement(AccessibilityChildren children = AccessibilityChildren::Ignore) &&;
    // accessibilitySortPriority(_:): the higher is read first, among those beside it; 0 without one.
    Element AccessibilitySortPriority(double priority) &&;
    // accessibilityAction(_:_:) for the default action, and accessibilityAdjustableAction(_:).
    Element AccessibilityAction(std::function<void()> action) &&;
    Element AccessibilityAdjustableAction(std::function<void(AccessibilityAdjustment)> action) &&;
    // All of it at once, for the components.
    Element Accessibility(AccessibilityProperties properties) &&;

    // What the pointer does over the view, for the modifiers above and those of Components.
    Element Responds(Responder responder) &&;

    // What a row says to its List (Components/List.h, where they are defined). listRowInsets(_:): in place of 4 above and below.
    // listRowSeparator(_:): whether the line under the row shows. listRowSeparatorTint(_:): its colour.
    Element ListRowInsets(EdgeInsets insets) &&;
    Element ListRowSeparator(bool visible) &&;
    Element ListRowSeparatorTint(Color color) &&;
    // swipeActions(edge:allowsFullSwipe:content:): what two fingers across the row bring out at an edge, the first the outermost
    // (Components/SwipeActions.h).
    Element SwipeActions(HorizontalEdge edge, std::vector<Components::SwipeAction> actions, bool allowsFullSwipe = true) &&;

    // The components' environment modifiers by name (defined in Components): buttonStyle(_:), controlSize(_:), imageScale(_:),
    // buttonBorderShape(_:), disabled(_:), tint(_:). Each is Environment<Key>(value).
    Element ButtonStyle(Components::ButtonStyle style) &&;
    Element ControlSize(Components::ControlSize size) &&;
    Element ImageScale(Components::ImageScale scale) &&;
    // contentTransition(_:): how a symbol below becomes another.
    Element ContentTransition(Components::ContentTransition transition) &&;
    Element ButtonBorderShape(Components::ButtonBorderShape shape) &&;
    Element Disabled(bool disabled = true) &&;
    // tint(_:): the accent colour of the controls below, in place of the program's; none for the program's again.
    Element Tint(std::optional<Color> color) &&;
    // minimumScaleFactor(_:): the texts below shrink to this part of their size, at the least, to fit the room they have.
    Element MinimumScaleFactor(double factor) &&;
    // lineLimit(_:): the texts below have at most this many lines, the last cut with an ellipsis; nullopt for as many as they need.
    Element LineLimit(std::optional<int> limit) &&;
    // dynamicTypeSize(_:): how large the person reads, which the text styles in the view follow (Components/Idiom.h).
    Element DynamicTypeSize(Components::DynamicTypeSize size) &&;
    // font(_:): the font of the texts and symbols in the view that say none of their own (Components/Font.h). The next ones change it: its weight, its design, its bold, its
    // italic, its monospaced design, its digits as wide as each other. The one nearest the text has the last word.
    Element Font(const Components::Font& font) &&;
    Element FontWeight(Text::FontWeight weight) &&;
    Element FontDesign(Text::FontDesign design) &&;
    Element Bold(bool on = true) &&;
    Element Italic(bool on = true) &&;
    Element Monospaced(bool on = true) &&;
    Element MonospacedDigit() &&;
    // labelStyle(_:): whether the labels in the view show their title, their icon or both.
    Element LabelStyle(Components::LabelStyle style) &&;
    // underline(_:color:) and strikethrough(_:color:): a line under the texts in the view and one through them, in their colour unless one is given.
    Element Underline(bool on = true, std::optional<Color> color = {}) &&;
    Element Strikethrough(bool on = true, std::optional<Color> color = {}) &&;
    // kerning(_:): points after each character. lineSpacing(_:): points between two lines of a text, past their height.
    Element Kerning(double points) &&;
    Element LineSpacing(double points) &&;
    // textCase(_:): the texts in the view shown in one case; none as they are written.
    Element TextCase(std::optional<Components::TextCase> to) &&;
    // foregroundStyle(_:): the colour of the texts and symbols in the view that have none of their own; the levels under the primary are lighter shades of it, or
    // the second and the third given. A level makes them that much lower.
    Element ForegroundStyle(const Color& primary) &&;
    Element ForegroundStyle(const Color& primary, const Color& secondary) &&;
    Element ForegroundStyle(const Color& primary, const Color& secondary, const Color& tertiary) &&;
    Element ForegroundStyle(Components::HierarchicalLevel level) &&;
    // multilineTextAlignment(_:): where the lines of the texts below stand in the width of the widest one.
    Element MultilineTextAlignment(Components::TextAlignment alignment) &&;

    // What the view presents over its window while the binding is true (Components/Presentation.h, where they are defined).
    // popover(isPresented:arrowEdge:content:): the arrow on that side of the view, the popover beyond it, or on another where it does not fit.
    // A press outside it, or Escape, closes it.
    Element Popover(Binding<bool> shown, Element content, Edge arrow = Edge::Top) &&;
    // sheet(isPresented:onDismiss:content:): the window is the sheet's until the binding is false; the content closes it with its own binding or
    // with DismissKey, and so does Escape.
    Element Sheet(Binding<bool> shown, Element content, std::function<void()> dismissed = {}) &&;
    // fullScreenCover(isPresented:onDismiss:content:): over the whole of an iPhone's screen; a Mac's window shows a sheet.
    Element FullScreenCover(Binding<bool> shown, Element content, std::function<void()> dismissed = {}) &&;
    // Of a sheet's content, for an iPhone's sheet: the heights it rests at, which a finger takes it from one to the other of, and the one it is at; the
    // grabber at its top; whether a finger cannot take it away; the height up to which what is behind it is neither dimmed nor out of reach; and the
    // radius of its corners.
    Element PresentationDetents(std::vector<Components::PresentationDetent> detents) &&;
    Element PresentationDetents(std::vector<Components::PresentationDetent> detents, Binding<Components::PresentationDetent> selection) &&;
    Element PresentationDragIndicator(bool visible) &&;
    Element InteractiveDismissDisabled(bool disabled = true) &&;
    Element PresentationBackgroundInteraction(Components::PresentationDetent upThrough) &&;
    Element PresentationCornerRadius(double radius) &&;
    // The buttons at the foot of a sheet, for the sheet's content (Components/SheetToolbar.h).
    Element SheetToolbar(Components::SheetToolbarItems items) &&;
    // inspector(isPresented:content:) with inspectorColumnWidth(_:): a column on the view's trailing side while the binding is true, on its own
    // glass, as tall as the view; the view gives it the room, in 0.25 seconds. The whole of a window with a sidebar has it in its NavigationSplitView.
    Element Inspector(Binding<bool> shown, Element content, double width = 270.0) &&;
    // alert(_:isPresented:actions:message:): any of the buttons closes it after its action. Without buttons it has an OK, and with one that
    // destroys and none that cancels a Cancel too.
    Element Alert(std::string title, Binding<bool> shown, std::vector<Components::AlertButton> buttons, std::string message = {}) &&;
    // confirmationDialog(_:isPresented:actions:message:): an alert that asks before something is done; it has a Cancel when none of the buttons is one.
    Element ConfirmationDialog(std::string title, Binding<bool> shown, std::vector<Components::AlertButton> buttons, std::string message = {}) &&;

    // searchSuggestions(_:): what the search fields in the view offer under themselves while they are typed in (Components/SearchSuggestions.h).
    Element SearchSuggestions(std::vector<Components::SearchSuggestion> suggestions) &&;

    // A bar under the window's toolbar, over the view, which begins below it and scrolls behind (Components/TitlebarAccessory.h); hidden, it
    // slides away in a quarter of a second. Several stand one under the other, the last one asked for on top.
    Element TitlebarAccessory(Element content, bool shown = true, double height = 36.0) &&;
    // The window's tabs in such a bar, the view what the chosen one shows (Components/WindowTabs.h).
    Element WindowTabs(std::vector<Components::WindowTab> tabs, Binding<std::string> chosen, Components::WindowTabOptions options) &&;
    // searchScopes(_:activation:_:): the places a search looks in, as such a bar of buttons of which one is on; there is none without titles.
    // `text` is what is searched for, where the bar waits for it.
    Element SearchScopes(std::vector<std::string> titles, Binding<int> chosen) &&;
    Element SearchScopes(std::vector<std::string> titles, Binding<int> chosen, Components::SearchScopeActivation activation, Binding<std::string> text) &&;

    // fileImporter(isPresented:allowedContentTypes:onCompletion:) and fileExporter(isPresented:defaultFilename:contentTypes:onCompletion:): the platform's dialog
    // while the binding is true, which is false again once it has closed (Platform/FileChooser.h). The action has the files chosen, or where to write; it is
    // not told of a dialog that was cancelled.
    Element FileImporter(Binding<bool> shown, Platform::FileKind kind, std::function<void(std::vector<std::filesystem::path>)> chosen, bool several = false) &&;
    Element FileExporter(Binding<bool> shown, std::string name, std::vector<Platform::FileKind> kinds, std::function<void(std::filesystem::path)> chosen) &&;

    // The system's print dialog, and then the document on the printer it answers (Components/Printing.h).
    Element PrintDialog(Binding<bool> shown, Components::PrintDocument document) &&;

    // badge(_:): a count or a word at the end of a row of a list or a sidebar (Components/Badge.h, where it is defined); an empty one is none.
    Element Badge(std::string text, bool prominent = false) &&;

    // What a page says to its window (Components/NavigationStack.h, where they are defined). navigationTitle(_:): the title, in place of the split
    // view's. toolbar(content:): the toolbar's items, those of a NavigationStack's top page.
    Element NavigationTitle(std::string title) &&;
    Element WindowToolbar(std::vector<Components::WindowToolbarItem> items) &&;
    // navigationBarTitleDisplayMode(_:): on an iPhone, whether the page's title is large until it scrolls.
    Element NavigationBarTitleDisplayMode(Components::TitleDisplayMode mode) &&;
    // toolbar(id:content:): items the person chooses, in a sheet and by dragging them (Components/ToolbarCustomization.h).
    Element WindowToolbar(Components::ToolbarCustomization toolbar) &&;

    const std::shared_ptr<const Detail::ElementModel>& Model() const { return model_; }
    const std::optional<std::string>& ExplicitId() const { return id_; }
    // The tags this element's modifiers set (only those set override the ones from above).
    const GlassItemTags& GlassTags() const { return glass_; }
    // What ZIndex gave, if it did.
    const std::optional<double>& DrawingIndex() const { return zIndex_; }

    // A value the element carries for the container it is put in (a view trait, layoutValue(key:value:)): a List reads its rows' and a Grid its
    // cells'. The modifiers around the element carry it on; a view with a body has only what was given to it from outside.
    template <class K>
    Element Trait(typename K::Value value) &&;
    template <class K>
    const typename K::Value* TraitOf() const {
        return Detail::TraitIn<K>(traits_.get());
    }
    const std::shared_ptr<const TraitValues>& Traits() const { return traits_; }
    // Another element's value of a key, where this one has none.
    Element TraitFrom(std::type_index key, std::shared_ptr<const void> value) &&;
    // What another element answers for itself (its id, its glass tags, its z index and its traits), answered by this one around it.
    Element Carrying(const Element& from) &&;

    // The view with what is told of its life.
    Element WithListener(Detail::Listener listener) &&;

private:
    // What the element answers for itself, taken from it for the modifier around it.
    Element TakeTraits();
    void PutTraits(Element&& traits);
    // The element under a preference modifier; the explicit id and the glass tags stay on the outside.
    Element WithPreference(Detail::PreferenceOps ops, std::shared_ptr<const void> value, std::function<void(void*)> transform, std::function<void(const void*)> action) &&;

    std::shared_ptr<const Detail::ElementModel> model_;
    std::optional<std::string> id_;
    GlassItemTags glass_;
    std::optional<double> zIndex_;
    std::shared_ptr<const TraitValues> traits_;
};

namespace Detail {

template <class V>
//@own: see InstanceOf
Element InstanceOf<V>::Body() {
    return view.body();
}

class EnvironmentModel final : public ElementModel {
public:
    //@own: an environment modifier over one child
    EnvironmentModel(Element child, std::function<void(EnvironmentValues&)> apply) : child(std::move(child)), apply(std::move(apply)) {}
    Kind GetKind() const override { return Kind::Environment; }
    std::type_index Type() const override { return typeid(EnvironmentModel); }
    Element child;
    std::function<void(EnvironmentValues&)> apply;
};

} // namespace Detail

template <class K>
//@own: wraps the element in an environment modifier; its traits stay on the outside
Element Element::Environment(typename K::Value value) && {
    Element traits = TakeTraits();
    auto model = std::make_shared<Detail::EnvironmentModel>(
        std::move(*this), [value](EnvironmentValues& env) { env.template Set<K>(value); });
    Element out(std::move(model));
    out.PutTraits(std::move(traits));
    return out;
}

//@own: see the declaration
template <class K>
Element Element::Trait(typename K::Value value) && {
    Element out = std::move(*this);
    auto traits = out.traits_ ? std::make_shared<TraitValues>(*out.traits_) : std::make_shared<TraitValues>();
    (*traits)[typeid(K)] = std::make_shared<const typename K::Value>(std::move(value));
    out.traits_ = std::move(traits);
    return out;
}

//@own: see the declaration
template <class K>
Element Element::Preference(typename K::Value value) && {
    return std::move(*this).WithPreference(Detail::PreferenceOps::Of<K>(), std::make_shared<const typename K::Value>(std::move(value)), nullptr, nullptr);
}

//@own: see the declaration
template <class K>
Element Element::TransformPreference(std::function<void(typename K::Value&)> transform) && {
    return std::move(*this).WithPreference(Detail::PreferenceOps::Of<K>(), nullptr, [transform = std::move(transform)](void* v) { transform(*static_cast<typename K::Value*>(v)); }, nullptr);
}

//@own: see the declaration
template <class K>
Element Element::OnPreferenceChange(std::function<void(const typename K::Value&)> action) && {
    return std::move(*this).WithPreference(Detail::PreferenceOps::Of<K>(), nullptr, nullptr, [action = std::move(action)](const void* v) { action(*static_cast<const typename K::Value*>(v)); });
}

//@own: see the declaration
template <class T, class F>
Element Element::OnChange(T value, F action, bool initial) && {
    Detail::Listener listener;
    listener.type = typeid(T), listener.value = std::make_shared<const T>(std::move(value)), listener.initial = initial;
    listener.equal = [](const void* a, const void* b) { return *static_cast<const T*>(a) == *static_cast<const T*>(b); };
    listener.changed = [action = std::move(action)](const void* from, const void* to) {
        if constexpr (std::invocable<F, const T&, const T&>) action(*static_cast<const T*>(from), *static_cast<const T*>(to));
        else action();
    };
    return std::move(*this).WithListener(std::move(listener));
}

//@own: see the declaration
template <class T>
Element Element::Animation(Runtime::Animation animation, T value) && {
    Detail::Listener listener;
    listener.type = typeid(T), listener.value = std::make_shared<const T>(std::move(value));
    listener.equal = [](const void* a, const void* b) { return *static_cast<const T*>(a) == *static_cast<const T*>(b); };
    listener.animation = std::move(animation);
    return std::move(*this).WithListener(std::move(listener));
}

// A view's namespace: @Namespace. Its id is kept by the view's node like a State, so it is the same for every description of the
// view while the node lives.
class Namespace {
public:
    //@own: a namespace with a new id; a copy made into a node binds to the node's kept id
    Namespace();
    //@own: the namespace's id
    NamespaceID ID() const { return *id_; }
    //@own: the namespace where an id in it is asked for
    operator NamespaceID() const { return *id_; }

private:
    State<NamespaceID> id_;
};

struct HStackOptions {
    VerticalAlignment alignment = VerticalAlignment::Center;
    std::optional<double> spacing = {};
};

struct VStackOptions {
    HorizontalAlignment alignment = HorizontalAlignment::Center;
    std::optional<double> spacing = {};
};

Element HStack(HStackOptions options, std::vector<Element> children);
Element VStack(VStackOptions options, std::vector<Element> children);
Element Leaf(LeafOptions options);
// A layout of the caller's over children (a custom Layout): `CustomLayout(Radial{}, first, second)`.
Element CustomLayout(std::shared_ptr<const LayoutSpec> spec, std::vector<Element> children);
// ZStack(alignment:content:).
Element ZStack(Alignment alignment, std::vector<Element> children);
// Spacer(minLength:).
Element Spacer(std::optional<double> minLength = std::nullopt);

// ViewThatFits(in:content:): the first of the children that fits on the axes, else the last.
struct ViewThatFitsOptions {
    bool horizontal = true, vertical = true;
};
Element ViewThatFits(ViewThatFitsOptions options, std::vector<Element> children);
// Both axes: `ViewThatFits(wide, narrow)`.
//@own: the children as they are written
template <class... More>
    requires(std::convertible_to<More, Element> && ...)
Element ViewThatFits(Element first, More&&... more) {
    std::vector<Element> children;
    children.reserve(1 + sizeof...(more));
    children.push_back(std::move(first));
    (children.push_back(Element(std::forward<More>(more))), ...);
    return ViewThatFits(ViewThatFitsOptions{}, std::move(children));
}

// What a GeometryReader tells its content: its size, and where it is.
class GeometryProxy {
public:
    //@own: a reader's bounds in the tree, and the flag of a content that asked where it is
    GeometryProxy(const Rect& bounds, bool* asked, std::optional<Rect> scroll = {}) : bounds_(bounds), asked_(asked), scroll_(scroll) {}
    //@own: size
    Size GetSize() const { return {bounds_.width, bounds_.height}; }
    //@own: frame(in: .global): asked for, the content is described again when the reader moves
    Rect GlobalFrame() const {
        *asked_ = true;
        return bounds_;
    }
    // bounds(of: .scrollView): what shows of the scroll view around, from the view's own corner; told to a VisualEffect, and none outside a scroll view.
    std::optional<Rect> ScrollBounds() const { return scroll_; }

private:
    Rect bounds_;
    bool* asked_;
    std::optional<Rect> scroll_;
};
// GeometryReader { proxy in content }: takes all it is proposed (0 without a proposal) and puts the content at its top leading corner.
Element GeometryReader(std::function<Element(const GeometryProxy&)> content);

// The value a view's geometry has for `of`, told when it is another than the last, the first one too (onGeometryChange(for:of:action:)).
//@own: a reader behind the view
template <class F, class A>
Element Element::OnGeometryChange(F of, A action) && {
    return std::move(*this).Background(GeometryReader([of = std::move(of), action = std::move(action)](const GeometryProxy& proxy) { return Spacer().OnChange(of(proxy), [action](const auto&, const auto& now) { action(now); }, true); }));
}

namespace Detail {
struct ScrollRequests;
} // namespace Detail

// What a ScrollViewReader hands its content: it moves the scroll view around one of the views in it.
class ScrollViewProxy {
public:
    explicit ScrollViewProxy(std::shared_ptr<Detail::ScrollRequests> requests) : requests_(std::move(requests)) {}
    // scrollTo(_:anchor:): the view with the id brought into its scroll view at the next layout, its anchor over the same place of what shows;
    // without an anchor the least that shows it. Inside WithAnimation it goes there animated. A row of a lazy stack that does not show is found by
    // its section's ids.
    void ScrollTo(std::string id, std::optional<UnitPoint> anchor = std::nullopt) const;

private:
    std::shared_ptr<Detail::ScrollRequests> requests_;
};
// ScrollViewReader { proxy in content }.
// Open seam: ScrollToOuter (whether the scroll views around the innermost one move too; here it alone does).
Element ScrollViewReader(std::function<Element(const ScrollViewProxy&)> content);

// Section(header:footer:) of a lazy stack or grid: its rows by their number, asked for when they show. `id` gives a row's id without its view:
// with it, a row the data gains or loses under an animation comes and goes with its transition, and ScrollTo finds one that does not show.
struct LazySection {
    std::optional<Element> header = {};
    std::size_t count = 0;
    std::function<Element(std::size_t)> row = {};
    std::optional<Element> footer = {};
    std::function<std::string(std::size_t)> id = {};
    std::function<void(const std::vector<std::size_t>& from, std::size_t to)> move = {};   // ForEachViews::OnMove's, which a List asks for
};
struct PinnedViews {
    bool sectionHeaders = false, sectionFooters = false;
};
// Where the rows are that a lazy stack placed last, from its start: what stands around it asks which row a point is on.
struct LazyRowPlace {
    std::size_t section = 0, row = 0;
    double start = 0.0, length = 0.0;
};
struct LazyRows {
    std::vector<LazyRowPlace> placed;
};
struct LazyVStackOptions {
    HorizontalAlignment alignment = HorizontalAlignment::Center;
    std::optional<double> spacing = {};   // none: the views' own
    PinnedViews pinned = {};
    std::shared_ptr<LazyRows> rows = {};   // told after each placement
};
// LazyVStack(alignment:spacing:pinnedViews:) { ForEach { } }: describes, measures and keeps only the rows its scroll view shows, and takes the
// rest at the mean of what it measured (Notes\SwiftUI\LazyStack26B131.md). Outside a scroll view with a scroller it has every row. A row with an
// id is known by it when the rows change, else by its number.
// Open seams: LazyPrefetch (rows made ahead in idle time), LazyRowRelease (a row that no longer shows is dropped with its state),
// LazyAnchorSpace (the row held still is the one nearest the top of what shows).
Element LazyVStack(LazyVStackOptions options, std::vector<LazySection> sections);

struct LazyHStackOptions {
    VerticalAlignment alignment = VerticalAlignment::Center;
    std::optional<double> spacing = {};
    PinnedViews pinned = {};
};
// LazyHStack(alignment:spacing:pinnedViews:): the same from the leading edge on.
Element LazyHStack(LazyHStackOptions options, std::vector<LazySection> sections);

// Where the views of a lazy grid are, for one that knows it before it has measured them: nothing is taken at a mean, and the grid's own columns and
// spacings are not used. The lengths are from the grid's start.
struct LazySpan {
    double start = 0.0, length = 0.0;
};
class LazyPlan {
public:
    virtual ~LazyPlan() = default;
    virtual std::vector<GridColumn> Columns(double across) const = 0;
    virtual LazySpan Header(double across, std::size_t section) const = 0;
    virtual LazySpan Footer(double across, std::size_t section) const = 0;
    virtual LazySpan Line(double across, std::size_t section, std::size_t line) const = 0;
    virtual double Length(double across) const = 0;
};
struct LazyVGridOptions {
    std::vector<GridItem> columns = {};
    HorizontalAlignment alignment = HorizontalAlignment::Center;
    std::optional<double> spacing = {};
    PinnedViews pinned = {};
    std::shared_ptr<const LazyPlan> plan = {};
};
struct LazyHGridOptions {
    std::vector<GridItem> rows = {};
    VerticalAlignment alignment = VerticalAlignment::Center;
    std::optional<double> spacing = {};
    PinnedViews pinned = {};
};
// A section of a grid whose cells are all at hand.
struct GridSection {
    std::optional<Element> header = {};
    std::vector<Element> cells = {};
};
// LazyVGrid(columns:alignment:spacing:pinnedViews:) and LazyHGrid(rows:alignment:spacing:pinnedViews:): as lazy as the stacks. A header takes
// the whole width across, and a section begins a row of its own.
Element LazyVGrid(LazyVGridOptions options, std::vector<LazySection> sections);
Element LazyVGrid(LazyVGridOptions options, std::vector<GridSection> sections);
Element LazyHGrid(LazyHGridOptions options, std::vector<LazySection> sections);
Element LazyHGrid(LazyHGridOptions options, std::vector<GridSection> sections);

// ForEach(_:id:content:): a view for each value of the data, known by the value's id, which no other child of its container has. Among the
// children of a stack it is all of its views; as a section of a lazy stack or grid they are asked for when they show.
struct ForEachViews {
    std::size_t count = 0;
    std::function<std::string(std::size_t)> id;
    std::function<Element(std::size_t)> view;
    std::function<void(const std::vector<std::size_t>& from, std::size_t to)> move = {};
    // onMove(perform:): the rows of a List are dragged to another place of their section. `from` has their numbers in order, and `to` is the
    // number of the row they are let go before, as they all were: what Move(values, from, to) takes.
    ForEachViews OnMove(std::function<void(const std::vector<std::size_t>& from, std::size_t to)> action) && { return move = std::move(action), std::move(*this); }
    //@own: the views as a section, with a header and a footer or without
    LazySection Section(std::optional<Element> header = std::nullopt, std::optional<Element> footer = std::nullopt) const {
        return {.header = std::move(header), .count = count, .row = view, .footer = std::move(footer), .id = id, .move = move};
    }
    //@own: a section of nothing else
    operator LazySection() const { return Section(); }
};

namespace Detail {

//@own: an id as the text a node keeps: a number's digits, any other as it is
template <class T>
std::string IdText(const T& id) {
    if constexpr (std::integral<T>) return std::to_string(id);
    else return std::string(id);
}

} // namespace Detail

//@own: see ForEachViews; `id` and `content` take a value of the data, which is kept
template <class Data, class Id, class Content>
    requires requires(const Data& data, Id id, Content content) { Detail::IdText(id(data[0])); Element(content(data[0])); }
ForEachViews ForEach(Data data, Id id, Content content) {
    const auto held = std::make_shared<const Data>(std::move(data));
    const auto idAt = [held, id](std::size_t i) { return Detail::IdText(id((*held)[i])); };
    return {held->size(), idAt, [held, idAt, content](std::size_t i) { return Element(content((*held)[i])).Id(idAt(i)); }};
}

// move(fromOffsets:toOffset:): the values at `from`, which are in order, before the one at `to`, kept in their order.
//@own: the two halves around the place, those that move between them
template <class T>
void Move(std::vector<T>& values, const std::vector<std::size_t>& from, std::size_t to) {
    std::vector<T> before, moved, after;
    std::size_t next = 0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const bool moves = next < from.size() && from[next] == i;
        if (moves) ++next;
        (moves ? moved : i < to ? before : after).push_back(std::move(values[i]));
    }
    values = std::move(before);
    for (std::vector<T>* const part : {&moved, &after}) values.insert(values.end(), std::make_move_iterator(part->begin()), std::make_move_iterator(part->end()));
}

//@own: ForEach(0..<count): a view for each number, which is its id
template <class Content>
    requires requires(Content content) { Element(content(std::size_t{0})); }
ForEachViews ForEach(std::size_t count, Content content) {
    return {count, [](std::size_t i) { return std::to_string(i); }, [content](std::size_t i) { return Element(content(i)).Id(std::to_string(i)); }};
}

namespace Detail {

//@own: a child as it is, a ForEach as its views
template <class C>
void AddChild(std::vector<Element>& children, C&& child) {
    if constexpr (std::same_as<std::remove_cvref_t<C>, ForEachViews>) {
        for (std::size_t i = 0; i < child.count; ++i) children.push_back(child.view(i));
    } else {
        children.push_back(Element(std::forward<C>(child)));
    }
}

} // namespace Detail

//@own: the children of a container, in order
template <class... C>
std::vector<Element> ChildrenOf(C&&... children) {
    std::vector<Element> out;
    out.reserve(sizeof...(C));
    (Detail::AddChild(out, std::forward<C>(children)), ...);
    return out;
}

//@own: the children as they are written
template <class L, class... C>
    requires(std::derived_from<L, LayoutSpec>)
Element CustomLayout(L layout, C&&... children) { return CustomLayout(std::make_shared<const L>(std::move(layout)), ChildrenOf(std::forward<C>(children)...)); }

struct GridOptions {
    Runtime::Alignment alignment = {};
    std::optional<double> horizontalSpacing = {}, verticalSpacing = {};   // none: what the cells ask of each other
};
// Grid(alignment:horizontalSpacing:verticalSpacing:) { GridRow { } }: columns as wide as their widest cell and rows as high as their highest. A
// child that is not a GridRow is a row of its own over every column. All the cells are there at once; a lazy grid makes those that show.
Element Grid(GridOptions options, std::vector<Element> rows);
struct GridRowOptions {
    std::optional<VerticalAlignment> alignment = {};   // none: the grid's
};
// GridRow(alignment:): a Grid's row, its children the cells. A trait given to the row is each cell's; another modifier belongs on the cells.
Element GridRow(GridRowOptions options, std::vector<Element> cells);

struct ScrollViewOptions {
    bool horizontal = false, vertical = true;
    EdgeInsets margins = {};   // contentMargins; 0 by default
    std::shared_ptr<Scroller> scroller = {};   // who holds the position; none: the content stays, and its owner moves it
    double underTop = 0.0;     // UnderTopBarKey's, for one inside ReachSafeArea
};
// ScrollView(axes) { content }. The position moves the drawing, not the layout. Components::ScrollContainer is a ScrollView that scrolls.
Element ScrollView(ScrollViewOptions options, Element content);
// The scroll view on to what a SafeAreaInset has put over an edge it meets, and up to the tree's top edge where it is placed right under what
// lies over that (UnderTopBarKey): its content goes under them, and begins past them.
Element ReachSafeArea(double underTop, Element scrollView);

//@own: children as variadic arguments
template <class... C>
Element HStack(HStackOptions options, C&&... children) {
    return HStack(options, ChildrenOf(std::forward<C>(children)...));
}

//@own: children as variadic arguments
template <class... C>
Element VStack(VStackOptions options, C&&... children) {
    return VStack(options, ChildrenOf(std::forward<C>(children)...));
}

//@own: HStack(alignment:spacing:) with the two in order, the children after
template <class... C>
Element HStack(VerticalAlignment alignment, double spacing, C&&... children) {
    return HStack(HStackOptions{alignment, spacing}, ChildrenOf(std::forward<C>(children)...));
}

//@own: VStack(alignment:spacing:) with the two in order, the children after
template <class... C>
Element VStack(HorizontalAlignment alignment, double spacing, C&&... children) {
    return VStack(VStackOptions{alignment, spacing}, ChildrenOf(std::forward<C>(children)...));
}

//@own: a Grid's rows as variadic arguments
template <class... C>
Element Grid(GridOptions options, C&&... rows) {
    return Grid(options, ChildrenOf(std::forward<C>(rows)...));
}

//@own: a row's cells as variadic arguments
template <class... C>
    requires(sizeof...(C) > 0 && !std::same_as<std::remove_cvref_t<std::tuple_element_t<0, std::tuple<C...>>>, GridRowOptions>)
Element GridRow(C&&... cells) {
    return GridRow(GridRowOptions{}, ChildrenOf(std::forward<C>(cells)...));
}

//@own: a row's cells as variadic arguments, after how they line up
template <class... C>
Element GridRow(GridRowOptions options, C&&... cells) {
    return GridRow(options, ChildrenOf(std::forward<C>(cells)...));
}

//@own: ZStack's children as variadic arguments
template <class... C>
Element ZStack(Alignment alignment, C&&... children) {
    return ZStack(alignment, ChildrenOf(std::forward<C>(children)...));
}

struct DrawItem {
    std::uint64_t node;
    std::string kind;
    Rect frame;
    std::vector<double> values;
    std::shared_ptr<const void> payload;
    TransitionPhase phase = TransitionPhase::Identity; // its own transition's, else its nearest transitioning ancestor's
    double phaseValue = 0.0;                           // TransitionPhaseValue's, animated
    bool leaving = false;                              // removed, kept until its exit transition ends
    GlassItemTags glass;
    std::shared_ptr<InputHandler> input = {};
    std::shared_ptr<const ResponderLink> responders = {};   // the modifiers around it that ask for the pointer, the innermost first
    bool hits = true;               // whether the pointer meets it
    bool drops = false;             // the whole frame of a drop destination, where drags alone meet it
    double opacity = 1.0;           // the product of the opacities around it
    double blur = 0.0;              // the radius of the blurs around it; with one there is a transform, the identity at the least
    std::vector<double> targets = {};   // where `values` go
    std::optional<DrawClip> clip = {};
    std::optional<Rect> viewport = {};  // what the scroll views around it show, for a leaf in one
    // The scales and turns around it, which its frame, its clip and its viewport are without; and the clip around those, where it is seen.
    std::optional<DrawTransform> transform = {};
    std::optional<DrawClip> outerClip = {};
    AccessibilityDescribe describe = nullptr;                      // LeafOptions'
    std::shared_ptr<const AccessibilityLink> accessibility = {};   // the modifiers around it that say something to a screen reader, the innermost first
    bool mirrored = false;   // from right to left: what it draws and the points its input is told are counted from its right edge
    bool rightToLeft = false;   // the direction it is laid out in, mirrored or not
    Size settled = {};          // the size it was given, where its frame goes
    Point settledAt = {};       // and the place
    std::shared_ptr<const Transaction> change = {};   // the animated update its frame last changed in, or it was removed in; none for one without animation
    std::optional<Color> tint = {};   // TintKey's
    // What it is drawn in: the effects around it, and the transform, the blur and the clip inside the innermost of those (all there are without one).
    std::shared_ptr<const DrawEffect> effect = {};
    DrawSpace within = {};
};
// What a leaf without a transition of its own draws at: the opacities around it, and SwiftUI's default transition (OpacityTransition: 1 at
// identity, 0 before it appears and after it goes, on the transaction's animation).
double ShownOpacity(const DrawItem& item);

// One node of the tree, for inspection: its id, its depth below the root, its type (a view's type name, a leaf's kind) and how
// many times its body has run since it was made (0 for a node without a body).
struct NodeRecord {
    std::uint64_t id;
    std::size_t depth;
    std::string type;
    std::size_t bodyRuns;
};

class Graph {
public:
    explicit Graph(Element root, EnvironmentValues environment = {});
    ~Graph();
    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;

    // Whether a state write waits for Update, one of another thread too.
    bool NeedsUpdate() const;
    // Runs again the body of each dirty node, top down, and diffs what it returns. The thread that calls it is the Graph's.
    void Update();
    // What asks the host for a frame when another thread wrote a state, called on that thread; an empty function before what it calls goes.
    void SetWake(std::function<void()> wake);
    // Proposes `available` to the root and places it at the origin; the frames and values that changed since the last layout
    // move to their new targets with the animation of the transaction the last Update's writes were made in.
    Size Layout(Size available);
    // How much lies past each edge of the root under what covers it there (leading: the left): the safe area ends at the root's own edges.
    void SetCovered(const EdgeInsets& covered);
    // The scroll views moved with no layout: the lazy stacks describe the rows that show now. True when the tree changed.
    bool FollowScroll();
    // The views a scroll view may stop at (ScrollTargetLayout) that are near what shows of it, or near a point of its content.
    std::vector<ScrollTargetView> ScrollTargets(const Scroller& scroller, Point about) const;
    // The animation clock: explicit host time. Removed nodes whose exit transition ended are dropped, then the scheduled runs
    // that are due run.
    void Advance(double seconds);
    // The host time: the sum of Advance.
    double Now() const;
    // Runs `action` once the host time reaches Now() + delay, inside a transaction whose animation is Animation.default; the
    // state it writes waits for the next Update. Answers a handle for CancelScheduled.
    std::uint64_t Schedule(double delay, std::function<void()> action);
    void CancelScheduled(std::uint64_t handle);
    // Receives each transition phase and each dropped node, as they happen.
    void SetTransitionConsumer(std::function<void(const TransitionEvent&)> consumer);
    // Whether any frame or value is still moving.
    bool Animating() const;
    // Every leaf, in tree order, with its frame and values as they are now.
    DrawList Draw() const;

    // The frame each node with an explicit id was last placed at, by its id.
    std::map<std::string, Rect> Frames() const;

    std::size_t NodeCount() const;
    // How many times bodies have run, all nodes together.
    std::size_t BodyRuns() const;
    // Every node, depth first in tree order.
    std::vector<NodeRecord> Nodes() const;

    // Internal: the node tree.
    struct Impl;
    friend std::vector<LaidView> Inspect(const Graph& graph);
    friend bool Adjust(Graph& graph, std::uint64_t node, std::size_t amount, double value);

private:
    std::unique_ptr<Impl> impl_;
};

// A place in a layout for what its owner draws: `width` and `height` its size, a side without one as long as it is offered.
Element Place(std::string id, std::optional<double> width, std::optional<double> height);
// Where a layout puts its places in the size it is offered: laid out once and not kept, for a surface that draws its own parts.
std::map<std::string, Rect> PlacesOf(Element layout, Size offered);

} // namespace Glassier::Runtime
