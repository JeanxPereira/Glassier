#pragma once

#include "LazyStack.h"

#include <Glassier/Runtime/Shared.h>
#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <array>
#include <set>
#include <span>
#include <unordered_set>

// The Graph's own: what an element is a description of, the node kept for it, and what the Graph does with them (View.cpp; the lazy stacks and
// grids in LazyGraph.cpp).
namespace Glassier::Runtime {

namespace Detail {

// The environment of what is being described, until it goes.
class EnvironmentScope {
public:
    explicit EnvironmentScope(const EnvironmentValues& environment);
    ~EnvironmentScope();
    EnvironmentScope(const EnvironmentScope&) = delete;
    EnvironmentScope& operator=(const EnvironmentScope&) = delete;

private:
    const EnvironmentValues* previous_;
};

struct HStackTag {};
struct VStackTag {};

class StackModel final : public ElementModel {
public:
    //@own: a stack's description: its axis, its children's alignment, its spacing and its children
    StackModel(Axis axis, AlignmentKey alignment, std::optional<double> spacing, std::vector<Element> children)
        : axis(axis), alignment(alignment), spacing(spacing), children(std::move(children)) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Stack; }
    //@own: an HStack and a VStack are different types
    std::type_index Type() const override { return axis == Axis::Horizontal ? typeid(HStackTag) : typeid(VStackTag); }
    Axis axis;
    AlignmentKey alignment;
    std::optional<double> spacing;
    std::vector<Element> children;
};

class LeafModel final : public ElementModel {
public:
    //@own: a drawable leaf's description
    explicit LeafModel(LeafOptions options) : options(std::move(options)) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Leaf; }
    //@own: every leaf is of one type
    std::type_index Type() const override { return typeid(LeafModel); }
    LeafOptions options;
};

class PriorityModel final : public ElementModel {
public:
    //@own: layoutPriority(_:) over one child
    PriorityModel(Element child, double priority) : child(std::move(child)), priority(priority) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Priority; }
    //@own: the modifier's type
    std::type_index Type() const override { return typeid(PriorityModel); }
    Element child;
    double priority;
};

class LayoutModel final : public ElementModel {
public:
    //@own: a layout's description: what lays its children out, and the children; `modified` is the one a modifier is around
    LayoutModel(std::shared_ptr<const LayoutSpec> spec, std::vector<Element> children, std::optional<std::size_t> modified = std::nullopt) : spec(std::move(spec)), children(std::move(children)), modified(modified) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Layout; }
    //@own: each layout is a type of its own
    std::type_index Type() const override {
        const LayoutSpec& layout = *spec;
        return typeid(layout);
    }
    std::shared_ptr<const LayoutSpec> spec;
    std::vector<Element> children;
    std::optional<std::size_t> modified;
};

struct ScrollVisual;

class EffectModel final : public ElementModel {
public:
    //@own: an effect by where the child is in its scroll view, its layout the child's
    EffectModel(Element child, std::shared_ptr<const ScrollVisual> visual) : child(std::move(child)), visual(std::move(visual)) {}
    //@own: an effect on what one child draws, its layout the child's
    EffectModel(Element child, std::optional<double> opacity, std::optional<double> clip) : child(std::move(child)), opacity(opacity), clip(clip) {}
    // A blur.
    //@own: an effect on what one child draws, its layout the child's
    explicit EffectModel(Element child, double blur) : child(std::move(child)), blur(blur) {}
    // A scale or a turn; what is animated of it is its amounts and its anchor.
    enum class Geometry { None, Scale, Rotation, Rotation3D };
    //@own: an effect on where one child draws, its layout the child's
    EffectModel(Element child, Geometry geometry, std::vector<double> values) : child(std::move(child)), geometry(geometry), values(std::move(values)) {}
    // What is more than a place (Effects.h); what is animated of it is its amounts, and its colour's components.
    enum class Drawing { None, Shadow, Filter, Blend, Group, Mask, MaskContent, Extend };
    //@own: an effect on how one child is drawn, its layout the child's
    EffectModel(Element child, Drawing drawing, std::vector<double> values = {}, ColorFilter::Kind filter = {}, BlendMode blend = {})
        : child(std::move(child)), values(std::move(values)), drawing(drawing), filter(filter), blend(blend) {}
    //@own: what its springs go to
    std::vector<double> Values() const { return geometry == Geometry::None && drawing == Drawing::None ? std::vector<double>{blur ? *blur : opacity.value_or(1.0)} : values; }
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Effect; }
    //@own: the modifier's type
    std::type_index Type() const override { return typeid(EffectModel); }
    Element child;
    std::optional<double> opacity;   // opacity(_:)
    std::optional<double> clip;      // the corner radius of a clip at the child's bounds
    std::optional<double> blur;      // the radius of blur(radius:opaque:)
    Geometry geometry = Geometry::None;
    std::vector<double> values;      // the scales across and down, or the turn in radians, then the anchor
    Drawing drawing = Drawing::None;
    ColorFilter::Kind filter{};
    BlendMode blend{};
    std::shared_ptr<const ScrollVisual> visual;
};

// What a scrollTransition or a visualEffect goes by.
struct ScrollVisual {
    std::array<VisualEffect, 3> phases;   // before, in and past what shows
    ScrollTransitionOptions options;
    std::function<VisualEffect(const GeometryProxy&)> by;   // a visualEffect's
};

// A namespace and an id in it.
using MatchedKey = std::pair<std::uint64_t, std::string>;

class MatchedModel final : public ElementModel {
public:
    //@own: one child, whose frame is shared with the views of the same key
    MatchedModel(Element child, MatchedKey key, MatchedGeometryOptions options) : child(std::move(child)), key(std::move(key)), options(options) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Matched; }
    //@own: the modifier's type
    std::type_index Type() const override { return typeid(MatchedModel); }
    Element child;
    MatchedKey key;
    MatchedGeometryOptions options;
};

class GeometryModel final : public ElementModel {
public:
    //@own: a GeometryReader: its content for a proxy
    explicit GeometryModel(std::function<Element(const GeometryProxy&)> content) : content(std::move(content)) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Geometry; }
    //@own: every reader is of one type
    std::type_index Type() const override { return typeid(GeometryModel); }
    std::function<Element(const GeometryProxy&)> content;
};

class LazyModel final : public ElementModel {
public:
    //@own: a lazy stack or grid: its sections, whose rows are asked for later
    LazyModel(Axis axis, double alignment, std::optional<double> spacing, PinnedViews pinned, std::vector<GridItem> items, std::vector<LazySection> sections)
        : axis(axis), alignment(alignment), spacing(spacing), pinned(pinned), items(std::move(items)), sections(std::move(sections)) {
        for (const LazySection& s : this->sections) count += Items(s);
    }
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Lazy; }
    //@own: every lazy stack and grid is of one type
    std::type_index Type() const override { return typeid(LazyModel); }
    enum class Role : std::uint8_t { Row, Footer, Header };   // in the order they are drawn in
    struct Item {
        std::size_t section = 0, row = 0;
        Role role = Role::Row;
    };
    //@own: a section's views, its header and footer with its rows
    static std::size_t Items(const LazySection& s) { return s.count + (s.header ? 1u : 0u) + (s.footer ? 1u : 0u); }
    //@own: which view of which section an index is
    Item At(std::size_t index) const {
        Item item;
        while (index >= Items(sections[item.section])) index -= Items(sections[item.section++]);
        const LazySection& s = sections[item.section];
        if (s.header && index == 0) item.role = Role::Header;
        else if (item.row = index - (s.header ? 1u : 0u); item.row == s.count) item.role = Role::Footer;
        return item;
    }
    //@own: the description of the view at an index
    Element Describe(const Item& item) const {
        const LazySection& s = sections[item.section];
        return item.role == Role::Header ? *s.header : item.role == Role::Footer ? *s.footer : s.row(item.row);
    }
    // The columns across a stack `across` wide: a grid's items', one for a stack.
    std::vector<GridColumn> Columns(double across) const;
    std::optional<std::unordered_set<std::string>> Ids() const;
    Axis axis;
    double alignment;   // across the axis, 0 at its start
    std::optional<double> spacing;
    PinnedViews pinned;
    std::vector<GridItem> items;   // a grid's; none for a stack
    std::vector<LazySection> sections;
    std::size_t count = 0;
    std::shared_ptr<LazyRows> rows;   // told where they are
    std::shared_ptr<const LazyPlan> plan;
};

// The scroll view a node was placed in: what it shows, in the coordinates of its content's layout.
struct ScrollContext {
    Scroller* scroller = nullptr;
    Rect bounds{};
    EdgeInsets margins{};
    bool horizontal = false, vertical = true;
    //@own: whether it scrolls along an axis
    bool Along(Axis axis) const { return axis == Axis::Vertical ? vertical : horizontal; }
};

// The safe area around what is being placed, and how much lies beyond each of its edges under what insets it (leading: the left).
struct SafeArea {
    Rect area{};
    EdgeInsets beyond{};
};

// What a lazy stack keeps between layouts.
struct LazyState {
    LazyEstimates estimates;
    std::optional<LazyRange> placed;
    std::uint64_t description = 0;     // which description of the stack is the present one
    ScrollContext scroll;
    SafeArea safe;
    double across = 0.0, from = 0.0, to = 0.0;   // the length across the rows were measured at, and what showed when they were placed
    double top = 0.0, bottom = 0.0;             // what the placed rows cover
    struct Held {
        std::optional<std::string> id;
        std::size_t index = 0;
        double along = 0.0;
    };
    std::unordered_set<std::string> added, removed;   // by the last description, one made with an animation
    std::optional<Animation> animation;   // that one, until the rows are placed: they are described as they are measured, out of any animation(_:value:)
    std::vector<Held> held;   // the rows placed last, for the one that is held still
    double length = 0.0, viewport = 0.0;
};

class PreferenceModel final : public ElementModel {
public:
    //@own: a preference written, transformed or observed over one child: the one of the three that is set
    PreferenceModel(Element child, PreferenceOps ops, std::shared_ptr<const void> value, std::function<void(void*)> transform, std::function<void(const void*)> action)
        : child(std::move(child)), ops(ops), value(std::move(value)), transform(std::move(transform)), action(std::move(action)) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Preference; }
    //@own: the modifier's type
    std::type_index Type() const override { return typeid(PreferenceModel); }
    Element child;
    PreferenceOps ops;
    std::shared_ptr<const void> value;
    std::function<void(void*)> transform;
    std::function<void(const void*)> action;
};

class ResponderModel final : public ElementModel {
public:
    //@own: one child, and what the pointer does over it
    ResponderModel(Element child, std::shared_ptr<const Responder> responder) : child(std::move(child)), responder(std::move(responder)) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Responder; }
    //@own: the modifier's type
    std::type_index Type() const override { return typeid(ResponderModel); }
    Element child;
    std::shared_ptr<const Runtime::Responder> responder;
};

class ListenerModel final : public ElementModel {
public:
    //@own: one child, whose life is told
    ListenerModel(Element child, Listener listener) : child(std::move(child)), listener(std::move(listener)) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::Listener; }
    //@own: the modifier's type
    std::type_index Type() const override { return typeid(ListenerModel); }
    Element child;
    Listener listener;
};

// What a reader's proxy asked for, until the layout does it. As a state, it is known to its node while the node lives.
struct ScrollRequests : StateBoxBase {
    struct Request {
        std::string id;
        std::optional<UnitPoint> anchor;
        Animation animation;
    };
    std::vector<Request> waiting;
};

class ScrollReaderModel final : public ElementModel {
public:
    //@own: a ScrollViewReader: its content for a proxy
    explicit ScrollReaderModel(std::function<Element(const ScrollViewProxy&)> content) : content(std::move(content)) {}
    //@own: see ElementModel
    Kind GetKind() const override { return Kind::ScrollReader; }
    //@own: every reader is of one type
    std::type_index Type() const override { return typeid(ScrollReaderModel); }
    std::function<Element(const ScrollViewProxy&)> content;
};

// The last three sizes asked for, by the exact proposal, the oldest replaced: a stack asks each child for several, and each of its children asks
// its own again.
struct ViewSizeCache {
    struct Entry {
        ProposedSize proposal;
        Size size;
    };
    std::array<Entry, 3> entries;
    std::size_t count = 0, next = 0;
    //@re D SwiftUICore ViewSizeCache.get(_:context:makeValue:)
    template <class Make>
    Size Get(const ProposedSize& proposal, const Make& make) {
        for (std::size_t i = 0; i < count; ++i)
            if (entries[i].proposal.width == proposal.width && entries[i].proposal.height == proposal.height) return entries[i].size;
        const Size size = make();
        entries[next] = {proposal, size};
        count = std::min(count + 1, entries.size()), next = (next + 1) % entries.size();
        return size;
    }
};

// The guides last asked for of a modifier at a size. Each places its child to answer, and placing asks the child for its own: without them kept,
// every modifier around a view doubles what one alignment costs.
struct GuideCache {
    struct Entry {
        AlignmentKey key;
        Size size;
        std::optional<double> guide;
    };
    std::array<Entry, 4> entries;
    std::size_t count = 0, next = 0;
    //@own: the guide kept for a key and a size, else made and kept in the oldest's place
    template <class Make>
    std::optional<double> Get(AlignmentKey key, Size size, const Make& make) {
        for (std::size_t i = 0; i < count; ++i)
            if (entries[i].key == key && entries[i].size.width == size.width && entries[i].size.height == size.height) return entries[i].guide;
        const std::optional<double> guide = make();
        entries[next] = {key, size, guide};
        count = std::min(count + 1, entries.size()), next = (next + 1) % entries.size();
        return guide;
    }
};

// A node of the tree: one element of the last description, with what it keeps between descriptions.
class Node final : public LayoutChild {
public:
    //@own: a node is released with its tree; its states stop marking it
    ~Node() override {
        for (auto& [offset, box] : slots) box->owner = nullptr;
        if (scrolls) scrolls->owner = nullptr;
        StopReading();
    }

    //@own: what its body read of the program's no longer runs it again
    void StopReading() {
        if (reading) std::exchange(reading, nullptr)->owner = nullptr;
    }

    // What its element carries, else what a view's body or a modifier's one child does.
    //@own: a trait goes out through what is one view, and not out of a stack
    const void* Carried(std::type_index key) const override {
        if (traits)
            if (const auto it = traits->find(key); it != traits->end()) return it->second.get();
        const ElementModel::Kind kind = model->GetKind();
        return kind == ElementModel::Kind::Leaf || kind == ElementModel::Kind::Stack || children.size() != 1 ? nullptr : children[0]->Carried(key);
    }

    //@own: a leaf answers with its sizing, a stack with its layout, any other node with its one child's
    Size SizeThatFits(const ProposedSize& proposal) override {
        switch (model->GetKind()) {
        case ElementModel::Kind::Leaf: return sizes.Get(proposal, [&] { return static_cast<const LeafModel&>(*model).options.sizing(proposal); });
        case ElementModel::Kind::Stack: answered = proposal; return sizes.Get(proposal, [&] { return stack->SizeThatFits(proposal); });
        case ElementModel::Kind::Layout: return sizes.Get(proposal, [&] { return Spec().SizeThatFits(proposal, proxies, context); });
        case ElementModel::Kind::Geometry: return GeometryReaderSize(proposal);
        case ElementModel::Kind::Lazy: return sizes.Get(proposal, [&] { return LazySize(proposal); });
        default: return children.empty() ? Size{} : children.front()->SizeThatFits(proposal);
        }
    }

    //@own: a leaf states its own guides, a view or a modifier its child's, a stack and a layout their children's where they place them
    std::optional<double> ExplicitAlignment(AlignmentKey key, Size size) override {
        switch (model->GetKind()) {
        case ElementModel::Kind::Leaf: {
            const auto& state = static_cast<const LeafModel&>(*model).options.explicitAlignment;
            return state ? state(key, size) : std::nullopt;
        }
        case ElementModel::Kind::Stack:
            // The guides are those of the size last answered, which may have come from the cache.
            stack->SizeThatFits(answered);
            return stack->ExplicitAlignment(key, size);
        case ElementModel::Kind::Layout: return guides.Get(key, size, [&] { return Spec().ExplicitAlignment(key, size, proxies, context); });
        case ElementModel::Kind::Geometry:
        case ElementModel::Kind::Lazy: return std::nullopt;
        default: return children.empty() ? std::nullopt : children.front()->ExplicitAlignment(key, size);
        }
    }

    //@own: a priority modifier answers with its value; a view or an environment modifier with its child's
    double LayoutPriority() override {
        switch (model->GetKind()) {
        case ElementModel::Kind::Priority: return static_cast<const PriorityModel&>(*model).priority;
        case ElementModel::Kind::Layout: return Spec().LayoutPriority(proxies);
        case ElementModel::Kind::Composite:
        case ElementModel::Kind::Effect:
        case ElementModel::Kind::Preference:
        case ElementModel::Kind::Listener:
        case ElementModel::Kind::Matched:
        case ElementModel::Kind::Responder:
        case ElementModel::Kind::ScrollReader:
        case ElementModel::Kind::Environment: return children.empty() ? 0.0 : children.front()->LayoutPriority();
        default: return 0.0;
        }
    }

    //@own: a leaf's spacing is Spacing.init(); a stack's its layout's; any other node's its child's
    Spacing GetSpacing() override {
        switch (model->GetKind()) {
        case ElementModel::Kind::Leaf: return Spacing::Leaf();
        case ElementModel::Kind::Stack: return stack->GetSpacing();
        case ElementModel::Kind::Layout: return Spec().GetSpacing(proxies, context);
        case ElementModel::Kind::Lazy: return Spacing::Leaf();
        default: return children.empty() ? Spacing::Leaf() : children.front()->GetSpacing();
        }
    }

    //@own: declared for the graph, which makes the rows (Graph::Impl::LazySize)
    Size LazySize(const ProposedSize& proposal);

    //@re D SwiftUICore GeometryReaderLayout.sizeThatFits(proposal:subviews:cache:)
    static Size GeometryReaderSize(const ProposedSize& proposal) { return {proposal.width.value_or(0.0), proposal.height.value_or(0.0)}; }

    //@own: the layout of a layout node, the inspector's in its place
    const LayoutSpec& Spec() const { return adjusted ? *adjusted : *static_cast<const LayoutModel&>(*model).spec; }

    Graph::Impl* graph = nullptr;
    std::uint64_t id = 0;
    std::size_t position = 0;
    std::size_t unnamed = 0;   // of one without an explicit id, how many such come before it
    std::shared_ptr<const ElementModel> model;
    std::optional<std::string> explicitId;
    std::optional<double> zIndex;
    std::shared_ptr<const TraitValues> traits;
    std::unique_ptr<ViewInstance> instance;
    std::map<std::size_t, std::shared_ptr<StateBoxBase>> slots;
    std::shared_ptr<StateBoxBase> reading;   // what a Shared its body read holds of it, one for each run
    std::vector<std::unique_ptr<Node>> children;
    std::vector<std::unique_ptr<Node>> leavingChildren; // removed, kept until their exit transition ends
    EnvironmentValues environment;
    std::optional<Size> shows;   // a scroll view's: the container of what is in it, once it was placed
    bool dirty = false;
    std::shared_ptr<const LayoutSpec> adjusted;   // Adjust's, of a layout
    std::optional<double> spacing;                // and of a stack
    std::size_t bodyRuns = 0;
    std::unique_ptr<StackLayout> stack;
    std::vector<LayoutChild*> proxies;   // a layout node's children, as its layout asks them
    LayoutContext context;               // what a layout node is told besides its proposal
    ViewSizeCache sizes;                 // of this layout pass
    GuideCache guides;                   // and of this one
    ProposedSize answered;               // the last proposal of a stack, or of a matchedGeometryEffect
    Rect target{};
    EdgeInsets beyond{};                 // a backgroundExtensionEffect's: how far it goes past its sides (leading: the left)
    std::optional<Rect> matched;         // a matchedGeometryEffect's: where its child was put, when another view is its source
    bool shown = true;                   // false while the layout around it chose another child
    std::optional<Rect> read;            // a GeometryReader's bounds its content was last described for
    bool askedPlace = false;             // that content asked where the reader is
    std::unique_ptr<LazyState> lazy;
    std::shared_ptr<ScrollRequests> scrolls;   // a ScrollViewReader's
    std::uint64_t description = 0;       // the one of the lazy stack around it that it was brought to
    int layer = 0;                       // a lazy stack's headers and footers are drawn over its rows
    std::shared_ptr<void> observed;      // the value a preference's action last had
    std::shared_ptr<const void> watched; // the value an onChange or an animation(_:value:) last had
    std::shared_ptr<const Transaction> within;   // what an animation(_:value:) makes of the changes below it, until they are laid out
    bool ticks = false;                  // a listener that wants the next turn of the clock
    std::shared_ptr<bool> appeared;      // of a listener: whether it was told so; a row that was only measured goes without
    std::vector<AnimatedValue> frame;  // x, y, width, height
    std::vector<AnimatedValue> values;
    std::vector<AnimatedValue> edges;   // a scrollTransition's: how whole the view is at each edge
    VisualEffect visual;                // a visualEffect's last
    std::optional<bool> visible;        // what onScrollVisibilityChange was told
    // Its own transition, when it was inserted or removed: the phase it moves to and the animated phase value.
    bool transitions = false;
    bool leaving = false;
    std::shared_ptr<const Transaction> change;   // DrawItem's
    TransitionPhase phase = TransitionPhase::Identity;
    std::optional<AnimatedValue> phaseValue;
    std::optional<Transition> transition;    // the one it names, while it comes or goes
    std::vector<AnimatedValue> moved;        // two numbers for each of its parts
    //@own: whether its own transition still runs
    bool Transitioning() const {
        return (phaseValue && !phaseValue->Settled()) || std::ranges::any_of(moved, [](const AnimatedValue& v) { return !v.Settled(); });
    }
};

} // namespace Detail

struct Graph::Impl {
    struct Scheduled {
        std::uint64_t handle;
        double at;
        std::function<void()> action;
    };

    std::optional<Element> rootElement;
    EnvironmentValues environment;
    std::unique_ptr<Detail::Node> root;
    bool needsUpdate = true;
    std::size_t bodyRuns = 0;
    std::uint64_t nextId = 1;
    Transaction pending;        // the transaction of this update's writes (the animated one, when any is)
    Transaction transaction;    // the one the running update applies
    Animation layoutAnimation;  // the one the next layout moves with
    std::shared_ptr<const Transaction> change;   // the update it is of
    // While a node is placed or moved: the layout's animation is the one the node gives what is below it.
    class Below {
    public:
        //@own: the layout's animation replaced by the node's, where it has one
        Below(Impl& graph, const Detail::Node& node);
        //@own: the layout's animation again
        ~Below();
        Below(const Below&) = delete;
        Below& operator=(const Below&) = delete;

    private:
        Impl* graph_ = nullptr;
        Animation animation_;
        std::shared_ptr<const Transaction> change_;
    };
    bool matches = false;       // some node has a matchedGeometryEffect
    bool follows = false;       // and is where another is
    std::map<Detail::MatchedKey, std::vector<std::uint64_t>> matched;   // the nodes of each id, its source first and the newest before the others
    bool scrollsTo = false;     // a ScrollViewReader was asked for a view
    bool aims = false;          // some node goes by where it is in its scroll view
    bool observes = false;      // some node has a preference's action
    Detail::ScrollContext scroll;   // the scroll view around what is being placed
    Detail::SafeArea safe;          // and the safe area
    EdgeInsets reached;             // how much of it the scroll view about to be placed goes under (leading: the left)
    Size available{};           // of the last layout
    EdgeInsets covered{};       // how much of the root lies under what is around it (Graph::SetCovered)
    bool unsettled = false;     // a layout ended with a lazy stack of another length, or a scroll view elsewhere: it runs again
    int making = 0;             // how many nodes are being made around the current reconcile
    double now = 0.0;
    std::uint64_t nextHandle = 1;
    std::vector<Scheduled> scheduled;
    std::vector<std::function<void()>> actions;   // what the views asked to be told, once what is under way is over
    std::shared_ptr<Detail::StateMail> mail = std::make_shared<Detail::StateMail>();
    std::function<void(const TransitionEvent&)> consumer;

    std::unique_ptr<Detail::Node> Make(const Element& element, std::size_t position, const EnvironmentValues& environment);
    void Apply(Detail::Node& node, const Element& element, const EnvironmentValues& environment, bool fresh);
    void RunBody(Detail::Node& node);
    void Reconcile(Detail::Node& parent, const std::vector<Element>& elements, const EnvironmentValues& environment);
    void Insert(Detail::Node& node);
    bool Moves(Detail::Node& node, TransitionPhase from, TransitionPhase to);
    std::unique_ptr<Detail::Node> TakeBack(Detail::Node& parent, const Element& element, std::size_t unnamed);
    void Remove(Detail::Node& parent, std::unique_ptr<Detail::Node> node);
    void Drop(Detail::Node& node);
    void Report(TransitionEvent::Kind kind, const Detail::Node& node, TransitionPhase phase, const Transaction& transaction);
    void VisitDirty(Detail::Node& node);
    // `container`: what containerRelativeFrame goes by there.
    void RefreshStacks(Detail::Node& node, std::optional<Axis> enclosing, Size container);
    bool relative = false;   // a view goes by its container's size, so a scroll view's is looked at
    void Place(Detail::Node& node, const Rect& bounds, const ProposedSize& proposal);
    void PlaceIn(Detail::Node& node, const Rect& bounds, const ProposedSize& proposal);
    void PlaceContent(Detail::Node& node, const Rect& bounds);
    Detail::Node& LazyItem(Detail::Node& node, std::size_t index);
    double LazySpacing(Detail::Node& node, std::size_t index, std::size_t columns);
    double LazyMeasure(Detail::Node& node, std::size_t index, Detail::LazyCursor& at, double across, std::span<const GridColumn> columns);
    void DescribeLazy(Detail::Node& node, const std::shared_ptr<const Detail::ElementModel>& model);
    bool LazyMoved(const Detail::Node& node) const;
    Size LazySize(Detail::Node& node, const ProposedSize& proposal);
    void PlaceLazy(Detail::Node& node, const Rect& bounds);
    Rect LazyBounds(const Detail::Node& node, std::size_t index) const;
    void Settle(Size available);
    void ScrollToTargets(Detail::Node& node);
    // The scroll view around a view, where it is, and what the ones around it leave of it.
    struct Seeing {
        Rect frame{}, clipped{};
        bool horizontal = false, vertical = true;
    };
    void Aim();   // ScrollEffects.cpp
    void Aim(Detail::Node& node, Point moved, const Seeing* seeing);
    static VisualEffect VisualOf(const Detail::Node& node);
    void ScrollToTarget(Detail::Node& reader, const Detail::ScrollRequests::Request& request);
    void ReleaseRows(Detail::Node& node, const std::set<std::size_t>& kept);
    std::shared_ptr<void> Preference(const Detail::Node& node, const Detail::PreferenceOps& ops) const;
    void TellPreferences(Detail::Node& node);
    // The transaction of what is below an animation(_:value:) whose value changed; null: the update's.
    std::shared_ptr<const Transaction> Listen(Detail::Node& node, const std::shared_ptr<const Detail::ElementModel>& model, bool fresh);
    std::shared_ptr<const Transaction> Animated(const Animation& animation) const;
    void RunActions();
    void MoveToTargets(Detail::Node& node);
    void Match();   // Matched.cpp
    void PlaceMatched(Detail::Node& node, const Rect& frame);
    void AdvanceNode(Detail::Node& node, double seconds);
};

// A child's frame in a layout's bounds: as it is, or from the other side right to left.
Rect Mirrored(const Rect& child, const Rect& bounds, LayoutDirection direction);
// How far a scroll view's node has moved what is in it.
Point ScrolledBy(const Detail::Node& view);

} // namespace Glassier::Runtime
