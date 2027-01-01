#include "Grid.h"
#include "Node.h"

#include <Glassier/Components/ControlParts.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <limits>

namespace Glassier::Runtime {

namespace {

thread_local const Detail::BindRange* g_bind = nullptr;
thread_local const EnvironmentValues* g_environment = nullptr;
thread_local Detail::Node* g_running = nullptr;   // the node whose body runs
std::uint64_t g_nextNamespace = 1;

} // namespace

using Detail::Node;

namespace Detail {

//@own: the bind range of the view being copied into a node
const BindRange* CurrentBind() {
    return g_bind;
}

//@own: see CurrentBind
void SetBind(const BindRange* range) {
    g_bind = range;
}

//@own: the state slot a node keeps at a State member's offset
std::shared_ptr<StateBoxBase> Slot(Node* node, std::size_t offset) {
    auto it = node->slots.find(offset);
    return it == node->slots.end() ? nullptr : it->second;
}

//@own: see Slot
void SetSlot(Node* node, std::size_t offset, std::shared_ptr<StateBoxBase> box) {
    box->mail = node->graph->mail;
    node->slots[offset] = std::move(box);
}

//@own: a state write marks its node dirty and keeps the transaction it was made in (an animated one over one that is not)
void StateChanged(Node* node) {
    if (!node) return;
    node->dirty = true;
    node->graph->needsUpdate = true;
    const Transaction* transaction = CurrentTransaction();
    if (!transaction) return;
    if (transaction->animation.Animates() || !node->graph->pending.animation.Animates()) node->graph->pending = *transaction;
}

//@own: see the header
void Readers::Add() {
    if (g_running == nullptr) return;
    if (!g_running->reading) {
        g_running->reading = std::make_shared<StateBoxBase>();
        g_running->reading->owner = g_running, g_running->reading->mail = g_running->graph->mail;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    std::erase_if(boxes_, [](const std::weak_ptr<StateBoxBase>& each) { return each.expired(); });
    if (std::ranges::none_of(boxes_, [](const std::weak_ptr<StateBoxBase>& each) { return each.lock() == g_running->reading; })) boxes_.push_back(g_running->reading);
}

//@own: a write of nothing for each view, by its Graph's mail even on the Graph's own thread: the window may be another than the writer's
void Readers::Tell() {
    std::vector<std::weak_ptr<StateBoxBase>> boxes;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        boxes = boxes_;
    }
    for (const std::weak_ptr<StateBoxBase>& each : boxes)
        if (const std::shared_ptr<StateBoxBase> box = each.lock()) box->mail->Post(box, [reader = box.get()] { StateChanged(reader->owner); }, true);
}

//@own: a node's environment for what is described for it outside its body
EnvironmentScope::EnvironmentScope(const EnvironmentValues& environment) : previous_(std::exchange(g_environment, &environment)) {}
//@own: the one before it again
EnvironmentScope::~EnvironmentScope() { g_environment = previous_; }

//@own: the environment of the node whose body runs (outside a body: the defaults)
const EnvironmentValues& CurrentEnvironment() {
    static const EnvironmentValues empty;
    return g_environment ? *g_environment : empty;
}

} // namespace Detail

//@own: two environments are equal when they hold the same keys with equal values
bool EnvironmentValues::operator==(const EnvironmentValues& other) const {
    if (entries_.size() != other.entries_.size()) return false;
    for (const auto& [key, entry] : entries_) {
        auto it = other.entries_.find(key);
        if (it == other.entries_.end()) return false;
        if (entry.value != it->second.value && !entry.equal(entry.value.get(), it->second.value.get())) return false;
    }
    return true;
}

//@own: an explicit identity replaces the position
Element Element::Id(std::string id) && {
    Element out = std::move(*this);
    out.id_ = std::move(id);
    return out;
}

//@own: what a modifier around the element answers for it: an element without a model that only carries them
Element Element::TakeTraits() {
    Element traits(std::shared_ptr<const Detail::ElementModel>{});
    traits.id_ = std::exchange(id_, std::nullopt), traits.glass_ = std::exchange(glass_, {}), traits.zIndex_ = std::exchange(zIndex_, std::nullopt);
    traits.traits_ = std::exchange(traits_, nullptr);
    return traits;
}
//@own: see TakeTraits
void Element::PutTraits(Element&& traits) { id_ = std::move(traits.id_), glass_ = std::move(traits.glass_), zIndex_ = traits.zIndex_, traits_ = std::move(traits.traits_); }
//@own: see the header
Element Element::Carrying(const Element& from) && {
    Element out = std::move(*this);
    out.id_ = from.id_, out.glass_ = from.glass_, out.zIndex_ = from.zIndex_, out.traits_ = from.traits_;
    return out;
}

//@own: see the header
Element Element::TraitFrom(std::type_index key, std::shared_ptr<const void> value) && {
    Element out = std::move(*this);
    if (out.traits_ && out.traits_->contains(key)) return out;
    auto traits = out.traits_ ? std::make_shared<TraitValues>(*out.traits_) : std::make_shared<TraitValues>();
    (*traits)[key] = std::move(value);
    out.traits_ = std::move(traits);
    return out;
}

//@re D SwiftUICore View.zIndex(_:)
Element Element::ZIndex(double value) && {
    Element out = std::move(*this);
    out.zIndex_ = value;
    return out;
}

//@own: wraps the element in a priority modifier; its traits stay on the outside
Element Element::LayoutPriority(double priority) && {
    Element traits = TakeTraits();
    Element out(std::make_shared<Detail::PriorityModel>(std::move(*this), priority));
    out.PutTraits(std::move(traits));
    return out;
}

namespace {

//@own: wraps the element in an effect, which answers for it
Element WithEffect(Element&& element, std::optional<double> opacity, std::optional<double> clip) {
    const Element own = element;
    return Element(std::make_shared<Detail::EffectModel>(std::move(element), opacity, clip)).Carrying(own);
}

} // namespace

//@re D SwiftUICore _OpacityEffect.effectValue(size:)
Element Element::Opacity(double opacity) && { return WithEffect(std::move(*this), opacity, std::nullopt); }
//@re D SwiftUICore _BlurEffect.effectValue(size:)
Element Element::Blur(double radius) && {
    const Element own = *this;
    return Element(std::make_shared<Detail::EffectModel>(std::move(*this), std::max(radius, 0.0))).Carrying(own);
}
//@re D SwiftUICore _ScaleEffect
Element Element::ScaleEffect(double scale, UnitPoint anchor) && { return std::move(*this).ScaleEffect(scale, scale, anchor); }
//@re D SwiftUICore _ScaleEffect
Element Element::ScaleEffect(double x, double y, UnitPoint anchor) && {
    using Effect = Detail::EffectModel;
    const Element own = *this;
    return Element(std::make_shared<Effect>(std::move(*this), Effect::Geometry::Scale, std::vector<double>{x, y, anchor.x, anchor.y})).Carrying(own);
}
//@re D SwiftUICore _RotationEffect
Element Element::RotationEffect(double degrees, UnitPoint anchor) && {
    using Effect = Detail::EffectModel;
    const Element own = *this;
    return Element(std::make_shared<Effect>(std::move(*this), Effect::Geometry::Rotation, std::vector<double>{degrees * std::numbers::pi / 180.0, anchor.x, anchor.y})).Carrying(own);
}
//@re D SwiftUICore _Rotation3DEffect
Element Element::Rotation3DEffect(double degrees, Rotation3DOptions options) && {
    using Effect = Detail::EffectModel;
    const Element own = *this;
    return Element(std::make_shared<Effect>(std::move(*this), Effect::Geometry::Rotation3D, std::vector<double>{degrees * std::numbers::pi / 180.0, options.x, options.y, options.z, options.anchor.x, options.anchor.y, options.anchorZ, options.perspective})).Carrying(own);
}
//@re D SwiftUICore View.transition(_:)
Element Element::Transition(Runtime::Transition transition) && { return std::move(*this).Trait<TransitionKey>(std::move(transition)); }
namespace {

//@own: wraps the element in an effect on how it is drawn, which answers for it
Element Drawn(Element&& element, Detail::EffectModel::Drawing drawing, std::vector<double> values = {}, ColorFilter::Kind filter = {}, BlendMode blend = {}) {
    const Element own = element;
    return Element(std::make_shared<Detail::EffectModel>(std::move(element), drawing, std::move(values), filter, blend)).Carrying(own);
}
//@own: a filter by an amount
Element Filtered(Element&& element, ColorFilter::Kind kind, std::vector<double> values) { return Drawn(std::move(element), Detail::EffectModel::Drawing::Filter, std::move(values), kind); }

//@re D SwiftUICore DisplayList.ViewUpdater.Model.merge
bool Identity(const ColorFilter& filter) {
    switch (filter.kind) {
    case ColorFilter::Kind::Saturation: case ColorFilter::Kind::Contrast: return filter.amount == 1.0;
    case ColorFilter::Kind::Grayscale: case ColorFilter::Kind::Brightness: case ColorFilter::Kind::HueRotation: return filter.amount == 0.0;
    case ColorFilter::Kind::Multiply: return filter.color == Color{1.0f, 1.0f, 1.0f, 1.0f};
    case ColorFilter::Kind::Invert: return false;
    }
    return false;
}

} // namespace

//@re D SwiftUICore View.shadow(color:radius:x:y:)
Element Element::Shadow(const Color& color, double radius, double x, double y) && {
    std::vector<double> values = Components::AnimatableColor(color);
    values.insert(values.end(), {radius, x, y});
    return Drawn(std::move(*this), Detail::EffectModel::Drawing::Shadow, std::move(values));
}
//@re D SwiftUICore _SaturationEffect
Element Element::Saturation(double amount) && { return Filtered(std::move(*this), ColorFilter::Kind::Saturation, {std::max(amount, 0.0)}); }
//@re D SwiftUICore _GrayscaleEffect
Element Element::Grayscale(double amount) && { return Filtered(std::move(*this), ColorFilter::Kind::Grayscale, {amount}); }
//@re D SwiftUICore _BrightnessEffect
Element Element::Brightness(double amount) && { return Filtered(std::move(*this), ColorFilter::Kind::Brightness, {amount}); }
//@re D SwiftUICore _ContrastEffect
Element Element::Contrast(double amount) && { return Filtered(std::move(*this), ColorFilter::Kind::Contrast, {amount}); }
//@re D SwiftUICore _HueRotationEffect
Element Element::HueRotation(double degrees) && { return Filtered(std::move(*this), ColorFilter::Kind::HueRotation, {degrees * std::numbers::pi / 180.0}); }
//@re D SwiftUICore _ColorInvertEffect
Element Element::ColorInvert() && { return Filtered(std::move(*this), ColorFilter::Kind::Invert, {}); }
//@re D SwiftUICore _ColorMultiplyEffect
Element Element::ColorMultiply(const Color& color) && { return Filtered(std::move(*this), ColorFilter::Kind::Multiply, Components::AnimatableColor(color)); }
//@re D SwiftUICore _BlendModeEffect
Element Element::BlendMode(Runtime::BlendMode mode) && { return Drawn(std::move(*this), Detail::EffectModel::Drawing::Blend, {}, {}, mode); }
//@re D SwiftUICore _CompositingGroupEffect
Element Element::CompositingGroup() && { return Drawn(std::move(*this), Detail::EffectModel::Drawing::Group); }
namespace {
struct ExtendedView {
    Element content;
    //@own: the effect, told what lies over the top of the tree
    Element body() const { return Drawn(Element(content), Detail::EffectModel::Drawing::Extend, {Env<UnderTopBarKey>()}); }
};
} // namespace
//@re D SwiftUI BackgroundExtensionView.body
Element Element::BackgroundExtensionEffect() && { return Element(ExtendedView{std::move(*this)}); }
//@re D SwiftUICore _MaskAlignmentEffect
Element Element::Mask(Element mask, Alignment alignment) && {
    return Drawn(std::move(*this).Overlay(Drawn(std::move(mask), Detail::EffectModel::Drawing::MaskContent), alignment), Detail::EffectModel::Drawing::Mask);
}
//@own: a clip at the element's bounds
Element Element::Clipped(double cornerRadius) && { return WithEffect(std::move(*this), std::nullopt, cornerRadius); }

// The item's explicit id and its namespace (Item +8, +16; GlassUnion26B131.md).
//@own: glassEffectID as a tag on the element, carried to the items below through the environment
Element Element::GlassEffectID(std::string id, NamespaceID ns) && {
    Element out = std::move(*this);
    out.glass_.id = GlassEffectIdentity{std::move(id), ns};
    return out;
}

// GroupIDKey and GroupNamespaceKey (the item transform closure 0x190cdb3d4 sets both when both are non-nil). Of two nested
// unions the inner one is kept here: which one SwiftUI's transforms leave is seam UnionTransformOrder.
//@own: glassEffectUnion as a tag on the element, carried to the items below through the environment
Element Element::GlassEffectUnion(std::string id, NamespaceID ns) && {
    Element out = std::move(*this);
    out.glass_.unionId = GlassEffectIdentity{std::move(id), ns};
    return out;
}

// TransitionKey (GlassMaterialize26B131.md).
//@own: glassEffectTransition as a tag on the element, carried to the items below through the environment
Element Element::GlassEffectTransition(Glassier::Runtime::GlassEffectTransition transition) && {
    Element out = std::move(*this);
    out.glass_.transition = transition;
    return out;
}

//@own: a namespace's id is drawn from a counter (seam NamespaceIDSource) and kept by the node's state slot
Namespace::Namespace() : id_(NamespaceID{g_nextNamespace++}) {}

//@own: an HStack's description (its default alignment, centre, is _HStackLayout.implicitRoot's)
Element HStack(HStackOptions options, std::vector<Element> children) {
    return Element(std::make_shared<Detail::StackModel>(Axis::Horizontal, AlignmentKey::Vertical(options.alignment),
                                                        options.spacing, Detail::Ungrouped(std::move(children))));
}

//@own: a VStack's description (its default alignment, centre, is _VStackLayout.implicitRoot's)
Element VStack(VStackOptions options, std::vector<Element> children) {
    return Element(std::make_shared<Detail::StackModel>(Axis::Vertical, AlignmentKey::Horizontal(options.alignment),
                                                        options.spacing, Detail::Ungrouped(std::move(children))));
}

//@own: a leaf's description
Element Leaf(LeafOptions options) {
    return Element(std::make_shared<Detail::LeafModel>(std::move(options)));
}

namespace {

//@own: a layout over children, as an element
Element MakeLayout(std::shared_ptr<const LayoutSpec> spec, std::vector<Element> children, std::optional<std::size_t> modified = std::nullopt) {
    return Element(std::make_shared<Detail::LayoutModel>(std::move(spec), std::move(children), modified));
}

} // namespace

//@own: a custom layout's description
Element CustomLayout(std::shared_ptr<const LayoutSpec> spec, std::vector<Element> children) {
    return MakeLayout(std::move(spec), std::move(children));
}

//@own: a ZStack's description
Element ZStack(Alignment alignment, std::vector<Element> children) {
    return MakeLayout(std::make_shared<ZStackLayout>(alignment), Detail::Ungrouped(std::move(children)));
}

//@own: a Spacer's description
Element Spacer(std::optional<double> minLength) {
    return MakeLayout(std::make_shared<SpacerLayout>(minLength), {});
}

//@own: a ScrollView's description
Element ScrollView(ScrollViewOptions options, Element content) {
    return MakeLayout(std::make_shared<ScrollViewLayout>(options.horizontal, options.vertical, options.margins, options.scroller, options.underTop), {std::move(content)});
}

//@own: a ReachSafeAreaLayout around the scroll view
Element ReachSafeArea(double underTop, Element scrollView) { return MakeLayout(std::make_shared<ReachSafeAreaLayout>(underTop), {std::move(scrollView)}); }

//@own: a ViewThatFits' description
Element ViewThatFits(ViewThatFitsOptions options, std::vector<Element> children) {
    return MakeLayout(std::make_shared<ViewThatFitsLayout>(options.horizontal, options.vertical), std::move(children));
}

namespace {

//@own: a grid's sections, their cells asked for by their number
std::vector<LazySection> SectionsOf(std::vector<GridSection> sections) {
    std::vector<LazySection> out;
    for (GridSection& s : sections) {
        const auto cells = std::make_shared<const std::vector<Element>>(std::move(s.cells));
        out.push_back({.header = std::move(s.header), .count = cells->size(), .row = [cells](std::size_t i) { return (*cells)[i]; }});
    }
    return out;
}

} // namespace

//@own: a lazy stack's description
Element LazyVStack(LazyVStackOptions options, std::vector<LazySection> sections) {
    auto model = std::make_shared<Detail::LazyModel>(Axis::Vertical, AlignmentFraction(options.alignment), options.spacing, options.pinned, std::vector<GridItem>{}, std::move(sections));
    model->rows = std::move(options.rows);
    return Element(std::move(model));
}

//@own: see LazyVStack
Element LazyHStack(LazyHStackOptions options, std::vector<LazySection> sections) {
    return Element(std::make_shared<Detail::LazyModel>(Axis::Horizontal, AlignmentFraction(options.alignment), options.spacing, options.pinned, std::vector<GridItem>{}, std::move(sections)));
}

//@own: a lazy grid's description
Element LazyVGrid(LazyVGridOptions options, std::vector<LazySection> sections) {
    auto model = std::make_shared<Detail::LazyModel>(Axis::Vertical, AlignmentFraction(options.alignment), options.spacing, options.pinned, std::move(options.columns), std::move(sections));
    model->plan = std::move(options.plan);
    return Element(std::move(model));
}

//@own: see LazyVGrid
Element LazyHGrid(LazyHGridOptions options, std::vector<LazySection> sections) {
    return Element(std::make_shared<Detail::LazyModel>(Axis::Horizontal, AlignmentFraction(options.alignment), options.spacing, options.pinned, std::move(options.rows), std::move(sections)));
}

//@own: see the header
Element LazyVGrid(LazyVGridOptions options, std::vector<GridSection> sections) { return LazyVGrid(std::move(options), SectionsOf(std::move(sections))); }
//@own: see the header
Element LazyHGrid(LazyHGridOptions options, std::vector<GridSection> sections) { return LazyHGrid(std::move(options), SectionsOf(std::move(sections))); }

//@own: a GeometryReader's description
Element GeometryReader(std::function<Element(const GeometryProxy&)> content) {
    return Element(std::make_shared<Detail::GeometryModel>(std::move(content)));
}

namespace {

// The explicit id and the glass tags are the modifier's too (its identity among its siblings), and the element keeps its own, so Frames gives
// the element's frame.
//@own: a modifier that lays its element out
Element Wrap(Element&& element, std::shared_ptr<const LayoutSpec> spec, std::vector<Element> before, std::vector<Element> after) {
    const Element own = element;
    const std::size_t modified = before.size();
    std::vector<Element> children = std::move(before);
    children.push_back(std::move(element));
    for (Element& e : after) children.push_back(std::move(e));
    return MakeLayout(std::move(spec), std::move(children), modified).Carrying(own);
}

} // namespace

//@own: see the header
Element Element::Padding(EdgeInsets insets) && { return Wrap(std::move(*this), std::make_shared<PaddingLayout>(EdgeSet::All, insets), {}, {}); }
//@own: see the header
Element Element::Padding(double length) && { return Wrap(std::move(*this), std::make_shared<PaddingLayout>(EdgeSet::All, EdgeInsets{length, length, length, length}), {}, {}); }
//@own: see the header
Element Element::Padding(EdgeSet edges, std::optional<double> length) && {
    std::optional<EdgeInsets> insets;
    if (length) insets = EdgeInsets{*length, *length, *length, *length};
    return Wrap(std::move(*this), std::make_shared<PaddingLayout>(edges, insets), {}, {});
}
//@own: see the header
Element Element::Frame(std::optional<double> width, std::optional<double> height, Alignment alignment) && { return Wrap(std::move(*this), std::make_shared<FrameLayout>(width, height, alignment), {}, {}); }
//@own: see the header
Element Element::Frame(FlexFrameOptions options) && { return Wrap(std::move(*this), std::make_shared<FlexFrameLayout>(options), {}, {}); }
//@own: see the header
Element Element::Frame(FrameOptions options) && { return std::move(*this).Frame(options.width, options.height, options.alignment); }
//@own: see the header
Element Element::FixedSize(bool horizontal, bool vertical) && { return Wrap(std::move(*this), std::make_shared<FixedSizeLayout>(horizontal, vertical), {}, {}); }
//@own: the primary first, the overlay drawn over it
Element Element::Overlay(Element secondary, Alignment alignment) && { return Wrap(std::move(*this), std::make_shared<SecondaryLayout>(alignment, 0), {}, {std::move(secondary)}); }
//@own: the background first, drawn under the primary
Element Element::Background(Element secondary, Alignment alignment) && {
    std::vector<Element> before;
    before.push_back(std::move(secondary));
    return Wrap(std::move(*this), std::make_shared<SecondaryLayout>(alignment, 1), std::move(before), {});
}
//@own: see the header
Element Element::Offset(double x, double y) && { return Wrap(std::move(*this), std::make_shared<OffsetLayout>(x, y), {}, {}); }
//@own: see the header
Element Element::Position(double x, double y) && { return Wrap(std::move(*this), std::make_shared<PositionLayout>(Point{x, y}), {}, {}); }
//@re D SwiftUICore View.alignmentGuide(_:computeValue:)
Element Element::AlignmentGuide(VerticalAlignment guide, std::function<double(const ViewDimensions&)> compute) && {
    return Wrap(std::move(*this), std::make_shared<AlignmentGuideLayout>(AlignmentKey::Vertical(guide), std::move(compute)), {}, {});
}
//@re D SwiftUICore View.alignmentGuide(_:computeValue:)
Element Element::AlignmentGuide(HorizontalAlignment guide, std::function<double(const ViewDimensions&)> compute) && {
    return Wrap(std::move(*this), std::make_shared<AlignmentGuideLayout>(AlignmentKey::Horizontal(guide), std::move(compute)), {}, {});
}
//@own: see the header
Element Element::ContainerRelativeFrame(ContainerRelativeOptions options) && { return Wrap(std::move(*this), std::make_shared<ContainerRelativeLayout>(std::move(options)), {}, {}); }
//@own: see the header
Element Element::AspectRatio(std::optional<double> ratio, ContentMode mode) && { return Wrap(std::move(*this), std::make_shared<AspectRatioLayout>(ratio, mode), {}, {}); }
//@own: see the header
Element Element::ScaledToFit() && { return std::move(*this).AspectRatio(std::nullopt, ContentMode::Fit); }
//@own: see the header
Element Element::ScaledToFill() && { return std::move(*this).AspectRatio(std::nullopt, ContentMode::Fill); }
//@own: see the header
Element Element::WithPreference(Detail::PreferenceOps ops, std::shared_ptr<const void> value, std::function<void(void*)> transform, std::function<void(const void*)> action) && {
    Element traits = TakeTraits();
    Element out(std::make_shared<Detail::PreferenceModel>(std::move(*this), ops, std::move(value), std::move(transform), std::move(action)));
    out.PutTraits(std::move(traits));
    return out;
}
//@own: see the header
Element Element::WithListener(Detail::Listener listener) && {
    Element traits = TakeTraits();
    Element out(std::make_shared<Detail::ListenerModel>(std::move(*this), std::move(listener)));
    out.PutTraits(std::move(traits));
    return out;
}
//@re D SwiftUICore View.onAppear(perform:)
Element Element::OnAppear(std::function<void()> action) && {
    Detail::Listener listener;
    listener.appeared = std::move(action);
    return std::move(*this).WithListener(std::move(listener));
}
//@re D SwiftUICore View.onDisappear(perform:)
Element Element::OnDisappear(std::function<void()> action) && {
    Detail::Listener listener;
    listener.disappeared = std::move(action);
    return std::move(*this).WithListener(std::move(listener));
}
//@own: the content first, the bar second
Element Element::SafeAreaBar(bool top, Element bar, HorizontalAlignment alignment, std::optional<double> spacing) && {
    return Wrap(std::move(*this), std::make_shared<InsetViewLayout>(top ? Edge::Top : Edge::Bottom, AlignmentKey::Horizontal(alignment), spacing, false), {}, {std::move(bar)});
}
//@own: centred across the edge
Element Element::SafeAreaInset(Edge edge, Element inset, std::optional<double> spacing) && {
    if (edge == Edge::Top || edge == Edge::Bottom) return std::move(*this).SafeAreaInset(edge, HorizontalAlignment::Center, std::move(inset), spacing);
    return std::move(*this).SafeAreaInset(edge, VerticalAlignment::Center, std::move(inset), spacing);
}
//@re D SwiftUICore View.safeAreaInset(edge:alignment:spacing:content:)
Element Element::SafeAreaInset(Edge edge, HorizontalAlignment alignment, Element inset, std::optional<double> spacing) && {
    return Wrap(std::move(*this), std::make_shared<InsetViewLayout>(edge, AlignmentKey::Horizontal(alignment), spacing, true), {}, {std::move(inset)});
}
//@re D SwiftUICore View.safeAreaInset(edge:alignment:spacing:content:)
Element Element::SafeAreaInset(Edge edge, VerticalAlignment alignment, Element inset, std::optional<double> spacing) && {
    return Wrap(std::move(*this), std::make_shared<InsetViewLayout>(edge, AlignmentKey::Vertical(alignment), spacing, true), {}, {std::move(inset)});
}

namespace {

//@own: the environment below an element: the tags its modifiers set override the ones from above
EnvironmentValues Tagged(const EnvironmentValues& env, const Element& element) {
    const GlassItemTags& own = element.GlassTags();
    if (!own.id && !own.unionId && !own.transition) return env;
    GlassItemTags tags = env.Get<GlassItemTagsKey>();
    if (own.id) tags.id = own.id;
    if (own.unionId) tags.unionId = own.unionId;
    if (own.transition) tags.transition = own.transition;
    EnvironmentValues out = env;
    out.Set<GlassItemTagsKey>(std::move(tags));
    return out;
}

} // namespace

//@own: a new node for an element, built with its children; made below a node that already existed, it is an insertion
std::unique_ptr<Node> Graph::Impl::Make(const Element& element, std::size_t position, const EnvironmentValues& env) {
    const bool inserted = root && making == 0;
    auto node = std::make_unique<Node>();
    node->graph = this;
    node->id = nextId++;
    node->position = position;
    node->explicitId = element.ExplicitId();
    ++making;
    Apply(*node, element, env, true);
    --making;
    if (inserted) Insert(*node);
    return node;
}

// A view re-runs its body when it is new, not equal to the last, sees another environment or is dirty; any other node takes
// the description and reconciles its children.
//@own: brings a node to a new description of it
void Graph::Impl::Apply(Node& node, const Element& element, const EnvironmentValues& outer, bool fresh) {
    const EnvironmentValues env = Tagged(outer, element);
    const bool environmentChanged = fresh || !(node.environment == env);
    node.environment = env;
    node.zIndex = element.DrawingIndex();
    node.traits = element.Traits();
    const auto& model = *element.Model();
    switch (model.GetKind()) {
    case Detail::ElementModel::Kind::Composite: {
        const auto& composite = static_cast<const Detail::CompositeModel&>(model);
        const bool same = !fresh && composite.SameView(*node.instance);
        if (!same) node.instance = composite.Instantiate(&node);
        node.model = element.Model();
        if (!same || environmentChanged || node.dirty) RunBody(node);
        else VisitDirty(node);
        break;
    }
    case Detail::ElementModel::Kind::Environment: {
        const auto& modifier = static_cast<const Detail::EnvironmentModel&>(model);
        node.model = element.Model();
        EnvironmentValues inner = env;
        modifier.apply(inner);
        Reconcile(node, {modifier.child}, inner);
        break;
    }
    case Detail::ElementModel::Kind::Priority:
        node.model = element.Model();
        Reconcile(node, {static_cast<const Detail::PriorityModel&>(model).child}, env);
        break;
    case Detail::ElementModel::Kind::Stack:
        node.model = element.Model();
        Reconcile(node, static_cast<const Detail::StackModel&>(model).children, env);
        break;
    case Detail::ElementModel::Kind::Layout:
        node.model = element.Model();
        Reconcile(node, static_cast<const Detail::LayoutModel&>(model).children, env);
        break;
    case Detail::ElementModel::Kind::Responder:
        node.model = element.Model();
        Reconcile(node, {static_cast<const Detail::ResponderModel&>(model).child}, env);
        break;
    case Detail::ElementModel::Kind::Effect:
        node.model = element.Model();
        aims = aims || static_cast<const Detail::EffectModel&>(model).visual;
        Reconcile(node, {static_cast<const Detail::EffectModel&>(model).child}, env);
        break;
    case Detail::ElementModel::Kind::Matched:
        node.model = element.Model(), matches = true;
        Reconcile(node, {static_cast<const Detail::MatchedModel&>(model).child}, env);
        break;
    case Detail::ElementModel::Kind::Preference: {
        const auto& preference = static_cast<const Detail::PreferenceModel&>(model);
        // Another key at the same place starts over.
        if (node.model && static_cast<const Detail::PreferenceModel&>(*node.model).ops.key != preference.ops.key) node.observed.reset();
        node.model = element.Model();
        observes = observes || preference.action != nullptr;
        Reconcile(node, {preference.child}, env);
        break;
    }
    case Detail::ElementModel::Kind::ScrollReader: {
        if (!node.scrolls) node.scrolls = std::make_shared<Detail::ScrollRequests>(), node.scrolls->owner = &node;
        node.model = element.Model();
        const Element content = [&] {
            const Detail::EnvironmentScope scope(env);
            return static_cast<const Detail::ScrollReaderModel&>(model).content(ScrollViewProxy(node.scrolls));
        }();
        Reconcile(node, {content}, env);
        break;
    }
    case Detail::ElementModel::Kind::Listener: {
        const std::shared_ptr<const Transaction> own = Listen(node, element.Model(), fresh);
        const Transaction outer = transaction;
        if (own) transaction = *own;
        Reconcile(node, {static_cast<const Detail::ListenerModel&>(model).child}, env);
        transaction = outer;
        break;
    }
    case Detail::ElementModel::Kind::Geometry:
        // Its content is described when it is placed (PlaceContent).
        node.model = element.Model(), node.read.reset();
        break;
    case Detail::ElementModel::Kind::Lazy:
        // Its rows are described when they show (LazyItem).
        DescribeLazy(node, element.Model());
        break;
    case Detail::ElementModel::Kind::Leaf: node.model = element.Model(); break;
    }
}

// The effect of the first update enqueues its appear action; the dispatcher of a value enqueues its action when the value is another than its last.
//@re D SwiftUICore ValueActionDispatcher.updateValue()
std::shared_ptr<const Transaction> Graph::Impl::Listen(Node& node, const std::shared_ptr<const Detail::ElementModel>& model, bool fresh) {
    const Detail::Listener& next = static_cast<const Detail::ListenerModel&>(*model).listener;
    const bool another = fresh || static_cast<const Detail::ListenerModel&>(*node.model).listener.type != next.type;   // another value at the same place starts over
    if (fresh) {
        node.appeared = std::make_shared<bool>(false);
        actions.push_back([there = std::weak_ptr<bool>(node.appeared), appeared = next.appeared] {
            const std::shared_ptr<bool> told = there.lock();
            if (!told) return;
            *told = true;
            if (appeared) appeared();
        });
    }
    std::shared_ptr<const Transaction> own;
    if (next.value) {
        const bool changed = !another && !next.equal(node.watched.get(), next.value.get());
        if (next.animation) {
            if (changed) own = Animated(*next.animation), node.within = own ? own : node.within;
        } else if (another ? next.initial : changed)
            actions.push_back([changed = next.changed, from = another ? next.value : node.watched, to = next.value] { changed(from.get(), to.get()); });
        node.watched = next.value;
    }
    node.ticks = static_cast<bool>(next.frame);
    aims = aims || next.visible;
    node.model = model;
    return own;
}

// The seed of the value is the one of the update when the value is another; the first value is no change.
//@re D SwiftUICore SwiftUI.(ChildTransaction in _530459AF10BEFD7ED901D8CE93C1E289).value.getter
std::shared_ptr<const Transaction> Graph::Impl::Animated(const Animation& animation) const {
    if (transaction.disablesAnimations) return nullptr;
    Transaction own = transaction;
    own.animation = animation;
    return std::make_shared<const Transaction>(std::move(own));
}

//@own: the layout's animation replaced by the node's, where it has one
Graph::Impl::Below::Below(Impl& graph, const Node& node) {
    if (!node.within) return;
    graph_ = &graph, animation_ = graph.layoutAnimation, change_ = graph.change;
    graph.layoutAnimation = node.within->animation;
    graph.change = node.within->animation.Animates() ? node.within : nullptr;
}

//@own: the layout's animation again
Graph::Impl::Below::~Below() {
    if (graph_ != nullptr) graph_->layoutAnimation = animation_, graph_->change = std::move(change_);
}

// UpdateGroup.enqueueAction: what an action asks for goes on after those before it.
//@own: the actions waiting, in their order
void Graph::Impl::RunActions() {
    for (const std::function<void()>& action : std::exchange(actions, {})) action();
}

//@own: runs a view's body in its environment and reconciles what it returns
void Graph::Impl::RunBody(Node& node) {
    ++bodyRuns;
    ++node.bodyRuns;
    node.dirty = false;
    node.StopReading();
    const EnvironmentValues* const previous = std::exchange(g_environment, &node.environment);
    Node* const around = std::exchange(g_running, &node);
    Element body = node.instance->Body();
    g_environment = previous, g_running = around;
    Reconcile(node, {std::move(body)}, node.environment);
}

// An old child is kept for a new element of the same identity (explicit id, else its place among those without one) and type; the rest are made new,
// and the old ones left over are removed. A child that was leaving comes back for an element of its identity.
//@own: the diff of a node's children
void Graph::Impl::Reconcile(Node& parent, const std::vector<Element>& elements, const EnvironmentValues& env) {
    std::vector<std::unique_ptr<Node>> old = std::move(parent.children);
    parent.children.clear();
    std::size_t unnamed = 0;
    for (std::size_t i = 0; i < elements.size(); ++i) {
        const Element& element = elements[i];
        auto match = std::find_if(old.begin(), old.end(), [&](const std::unique_ptr<Node>& candidate) {
            if (!candidate || candidate->model->Type() != element.Model()->Type()) return false;
            if (element.ExplicitId()) return candidate->explicitId == element.ExplicitId();
            return !candidate->explicitId && candidate->unnamed == unnamed;
        });
        if (match != old.end()) {
            std::unique_ptr<Node> kept = std::move(*match);
            kept->position = i;
            Apply(*kept, element, env, false);
            parent.children.push_back(std::move(kept));
        } else if (std::unique_ptr<Node> back = TakeBack(parent, element, unnamed)) {
            back->position = i;
            Apply(*back, element, env, false);
            parent.children.push_back(std::move(back));
        } else {
            parent.children.push_back(Make(element, i, env));
        }
        parent.children.back()->unnamed = unnamed;
        if (!element.ExplicitId()) ++unnamed;
    }
    for (auto& left : old)
        if (left) Remove(parent, std::move(left));
}

namespace {

// A view's own, else the one its body has, which is a trait of the view.
//@re D SwiftUICore TransitionTraitKey.defaultValue.getter
const Transition* TransitionOf(const Node& node) {
    if (const Transition* own = Detail::TraitIn<TransitionKey>(node.traits.get())) return own;
    return node.model->GetKind() == Detail::ElementModel::Kind::Composite && !node.children.empty() ? TransitionOf(*node.children.front()) : nullptr;
}

} // namespace

// Each part goes on its own animation, else on the transaction's; what already moves turns around from where it is.
//@own: the numbers of a node's transition sent from one phase to another; whether any of them animates
bool Graph::Impl::Moves(Node& node, TransitionPhase from, TransitionPhase to) {
    if (const Transition* own = TransitionOf(node)) node.transition = *own;
    if (!node.transition) return transaction.animation.Animates();
    const std::vector<Transition::Part>& parts = node.transition->Parts();
    const auto at = [](const Transition::Part& part, TransitionPhase phase) {
        return phase == TransitionPhase::WillAppear ? part.appearing : phase == TransitionPhase::DidDisappear ? part.disappearing : Transition::At(part.effect);
    };
    if (node.moved.size() != 2 * parts.size()) {
        node.moved.clear();
        for (const Transition::Part& part : parts)
            for (const double v : at(part, from)) node.moved.emplace_back(v);
    }
    bool animates = false;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const Animation& animation = parts[i].animation ? *parts[i].animation : transaction.animation;
        const std::array<double, 2> target = at(parts[i], to);
        for (std::size_t k = 0; k < 2; ++k) {
            AnimatedValue& v = node.moved[2 * i + k];
            if (animation.Animates()) v.SetTarget(target[k], animation.Value());
            else v.Jump(target[k]);
        }
        animates = animates || animation.Animates();
    }
    return animates;
}

// Under an animated transaction: willAppear, then identity, the phase value from -1 to 0 on the transaction's animation. Without
// one: identity at once.
//@own: an inserted node's entry transition, reported to the consumer
void Graph::Impl::Insert(Node& node) {
    node.transitions = true;
    node.phase = TransitionPhase::Identity;
    Moves(node, TransitionPhase::WillAppear, TransitionPhase::Identity);
    if (transaction.animation.Animates()) {
        Report(TransitionEvent::Kind::Phase, node, TransitionPhase::WillAppear, transaction);
        node.phaseValue.emplace(TransitionPhaseValue(TransitionPhase::WillAppear));
        node.phaseValue->SetTarget(TransitionPhaseValue(TransitionPhase::Identity), transaction.animation.Value());
    }
    Report(TransitionEvent::Kind::Phase, node, TransitionPhase::Identity, transaction);
}

// Under an animation: didDisappear, kept with its last frame and the phase value from 0 to 1 on the transaction's
// animation (seam RemovalCompletion). Without one, or with nothing to show of it: didDisappear and dropped at once.
//@own: a removed node's exit transition, reported to the consumer
void Graph::Impl::Remove(Node& parent, std::unique_ptr<Node> node) {
    node->transitions = true;
    node->leaving = true;
    node->phase = TransitionPhase::DidDisappear;
    node->change = transaction.animation.Animates() ? std::make_shared<const Transaction>(transaction) : nullptr;
    Report(TransitionEvent::Kind::Phase, *node, TransitionPhase::DidDisappear, transaction);
    if (Moves(*node, TransitionPhase::Identity, TransitionPhase::DidDisappear)) {
        if (transaction.animation.Animates()) {
            const double from = node->phaseValue ? node->phaseValue->Value() : TransitionPhaseValue(TransitionPhase::Identity);
            node->phaseValue.emplace(from);
            node->phaseValue->SetTarget(TransitionPhaseValue(TransitionPhase::DidDisappear), transaction.animation.Value());
        }
        parent.leavingChildren.push_back(std::move(node));
        return;
    }
    Drop(*node);
}

// The glass container matches the item that comes with the one that goes, so an item with a glass id stays two.
//@re D SwiftUICore DynamicContainerInfo.unremoveItem
std::unique_ptr<Node> Graph::Impl::TakeBack(Node& parent, const Element& element, std::size_t unnamed) {
    auto& leaving = parent.leavingChildren;
    const auto found = std::ranges::find_if(leaving, [&](const std::unique_ptr<Node>& node) {
        if (node->model->Type() != element.Model()->Type() || node->environment.Get<GlassItemTagsKey>().id) return false;
        return element.ExplicitId() ? node->explicitId == element.ExplicitId() : !node->explicitId && node->unnamed == unnamed;
    });
    if (found == leaving.end()) return nullptr;
    std::unique_ptr<Node> node = std::move(*found);
    leaving.erase(found);
    node->leaving = false;
    node->phase = TransitionPhase::Identity;
    Moves(*node, TransitionPhase::DidDisappear, TransitionPhase::Identity);
    if (node->phaseValue) {
        if (transaction.animation.Animates()) node->phaseValue->SetTarget(TransitionPhaseValue(TransitionPhase::Identity), transaction.animation.Value());
        else node->phaseValue->Jump(TransitionPhaseValue(TransitionPhase::Identity));
    }
    Report(TransitionEvent::Kind::Phase, *node, TransitionPhase::Identity, transaction);
    return node;
}

//@own: a node and the leaving nodes below it are reported dropped; the caller releases it
void Graph::Impl::Drop(Node& node) {
    auto below = [this](auto& self, Node& n) -> void {
        for (auto& child : n.children) self(self, *child);
        if (n.model->GetKind() == Detail::ElementModel::Kind::Listener && *n.appeared)
            if (const auto& gone = static_cast<const Detail::ListenerModel&>(*n.model).listener.disappeared) actions.push_back(gone);
        for (auto& child : n.leavingChildren) {
            self(self, *child);
            Report(TransitionEvent::Kind::Dropped, *child, TransitionPhase::DidDisappear, Transaction{});
        }
    };
    below(below, node);
    Report(TransitionEvent::Kind::Dropped, node, TransitionPhase::DidDisappear, Transaction{});
}

//@own: hands a transition event to the consumer, with the tags the node's items carry
void Graph::Impl::Report(TransitionEvent::Kind kind, const Node& node, TransitionPhase phase, const Transaction& t) {
    if (!consumer) return;
    TransitionEvent event;
    event.kind = kind;
    event.node = node.id;
    event.phase = phase;
    event.transaction = t;
    event.glass = node.environment.Get<GlassItemTagsKey>();
    consumer(event);
}

//@own: below a node whose body did not run, only dirty views run theirs
void Graph::Impl::VisitDirty(Node& node) {
    for (auto& child : node.children) {
        if (child->dirty && child->instance) RunBody(*child);
        else VisitDirty(*child);
    }
}

//@own: each stack's layout takes its children again (HVStack.updateCache), the innermost first; leaving children take no part
void Graph::Impl::RefreshStacks(Node& node, std::optional<Axis> enclosing, Size container) {
    const bool stack = node.model->GetKind() == Detail::ElementModel::Kind::Stack;
    // A view or a modifier passes the enclosing stack's axis on (SpacerLayoutComputer's dynamicOrientation), to what it modifies when it lays that out
    // (UnaryLayout.makeViewImpl 0x190ba5844 leaves stackOrientation as it is); a layout of several has none for its children (Layout.makeLayoutView).
    const bool layout = node.model->GetKind() == Detail::ElementModel::Kind::Layout;
    const std::optional<Axis> inner = stack ? std::optional<Axis>(static_cast<const Detail::StackModel&>(*node.model).axis) : layout ? std::nullopt : enclosing;
    const bool scrolled = layout && node.Spec().ScrolledBy() != nullptr;
    if (layout && node.Spec().ContainerRelative()) relative = true;
    const std::optional<std::size_t> modified = layout ? static_cast<const Detail::LayoutModel&>(*node.model).modified : std::nullopt;
    for (std::size_t i = 0; i < node.children.size(); ++i) RefreshStacks(*node.children[i], modified == i ? enclosing : inner, scrolled ? node.shows.value_or(container) : container);
    node.context.container = container, node.context.enclosingAxis = enclosing, node.context.direction = node.environment.Get<LayoutDirectionKey>(), node.sizes = {}, node.guides = {}, node.answered = {};
    if (node.model->GetKind() == Detail::ElementModel::Kind::Layout) {
        node.proxies.clear();
        for (auto& child : node.children) node.proxies.push_back(child.get());
        return;
    }
    if (!stack) return;
    const auto& model = static_cast<const Detail::StackModel&>(*node.model);
    node.stack = std::make_unique<StackLayout>(model.axis, model.alignment, node.spacing ? node.spacing : model.spacing, node.context.direction);
    std::vector<LayoutChild*> proxies;
    for (auto& child : node.children) proxies.push_back(child.get());
    node.stack->Update(std::move(proxies));
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.commitPlacements(in:proposal:)
Rect Mirrored(const Rect& child, const Rect& bounds, LayoutDirection direction) {
    if (direction == LayoutDirection::LeftToRight) return child;
    return {bounds.x + bounds.width - (child.x + child.width - bounds.x), child.y, child.width, child.height};
}

// contentOffset counts from the leading edge: from right to left the content begins at the right and goes that way.
//@re D SwiftUICore ScrollGeometry.applyLayoutDirection(_:contentSize:)
Point ScrolledBy(const Node& view) {
    const Point at = view.Spec().ScrolledBy()->Position();
    return {view.context.direction == LayoutDirection::RightToLeft ? at.x : -at.x, -at.y};
}

// The content is described again when it is new or its environment is, or when the reader's size changed, or its place if the content asked for
// it. The first content is not an insertion; a later change is, in the layout's animation.
//@re D SwiftUICore GeometryReaderLayout.placeSubviews(in:proposal:subviews:cache:)
void Graph::Impl::PlaceContent(Node& node, const Rect& bounds) {
    const bool same = node.read && node.read->width == bounds.width && node.read->height == bounds.height
                      && (!node.askedPlace || (node.read->x == bounds.x && node.read->y == bounds.y));
    if (!same) {
        node.read = bounds, node.askedPlace = false;
        Element content = [&] {
            const Detail::EnvironmentScope scope(node.environment);
            return static_cast<const Detail::GeometryModel&>(*node.model).content(GeometryProxy(bounds, &node.askedPlace));
        }();
        const bool first = node.children.empty();
        const Transaction outer = transaction;
        transaction.animation = layoutAnimation;
        if (first) ++making;
        Reconcile(node, {std::move(content)}, node.environment);
        if (first) --making;
        transaction = outer;
        for (auto& child : node.children) RefreshStacks(*child, std::nullopt, node.context.container);
    }
    const ProposedSize inner{bounds.width, bounds.height};
    for (auto& child : node.children) {
        const Size size = child->SizeThatFits(inner);
        Place(*child, Mirrored({bounds.x, bounds.y, size.width, size.height}, bounds, node.context.direction), inner);
    }
}

// Each writer replaces what is below it; the others see their children's values, the first as it is and the next ones reduced into it.
//@re D SwiftUICore PreferenceCombiner.value.getter
std::shared_ptr<void> Graph::Impl::Preference(const Node& node, const Detail::PreferenceOps& ops) const {
    const Detail::PreferenceModel* own = node.model->GetKind() == Detail::ElementModel::Kind::Preference ? &static_cast<const Detail::PreferenceModel&>(*node.model) : nullptr;
    if (own && own->ops.key != ops.key) own = nullptr;
    if (own && own->value) return ops.copy(own->value.get());
    std::shared_ptr<void> value;
    for (const auto& child : node.children) {
        if (!child->shown) continue;
        std::shared_ptr<void> next = Preference(*child, ops);
        if (!next) continue;
        if (value) ops.reduce(value.get(), next.get());
        else value = std::move(next);
    }
    if (own && own->transform) {
        if (!value) value = ops.initial();
        own->transform(value.get());
    }
    return value;
}

//@re D SwiftUICore PreferenceBinder.updateValue()
void Graph::Impl::TellPreferences(Node& node) {
    for (auto& child : node.children)
        if (child->shown) TellPreferences(*child);
    if (node.model->GetKind() != Detail::ElementModel::Kind::Preference) return;
    const auto& preference = static_cast<const Detail::PreferenceModel&>(*node.model);
    if (!preference.action || node.children.empty()) return;
    std::shared_ptr<void> value = Preference(*node.children.front(), preference.ops);
    if (!value) value = preference.ops.initial();
    if (node.observed && preference.ops.equal(node.observed.get(), value.get())) return;
    node.observed = value;
    // The action may write a state its own node's model hangs from.
    const auto action = preference.action;
    action(value.get());
}

namespace {

constexpr double kSameEdge = 0.5;   // two edges are one within this

//@own: leading and trailing changed for left and right, or back
EdgeInsets Sided(const EdgeInsets& e, LayoutDirection direction) {
    return direction == LayoutDirection::LeftToRight ? e : EdgeInsets{e.top, e.trailing, e.bottom, e.leading};
}

//@own: how much of what lies beyond the safe area a rectangle meets, on each side
EdgeInsets Met(const Rect& r, const Detail::SafeArea& safe) {
    const Rect& a = safe.area;
    const auto at = [](double edge, double with, double beyond) { return std::abs(edge - with) < kSameEdge ? beyond : 0.0; };
    return {at(r.y, a.y, safe.beyond.top), at(r.x, a.x, safe.beyond.leading), at(r.y + r.height, a.y + a.height, safe.beyond.bottom), at(r.x + r.width, a.x + a.width, safe.beyond.trailing)};
}

//@own: a rectangle longer by insets on each side
Rect Outset(const Rect& r, const EdgeInsets& by) { return {r.x - by.leading, r.y - by.top, r.width + by.leading + by.trailing, r.height + by.top + by.bottom}; }

} // namespace

//@own: a stack places its children where its layout puts them, with the proposal each was sized with; a leaf keeps its frame
void Graph::Impl::Place(Node& node, const Rect& placed, const ProposedSize& proposal) {
    const Below below(*this, node);
    Rect bounds = placed;
    const Detail::SafeArea around = safe;
    // A view the safe area's insets cover goes on to the outer edges, and what it holds begins past them.
    const EdgeSet reaches = node.model->GetKind() == Detail::ElementModel::Kind::Layout ? node.Spec().ReachesSafeArea() : EdgeSet{};
    if (reaches) {
        const EdgeInsets met = Met(bounds, safe), in = Sided(met, node.context.direction);
        const EdgeInsets under = Sided({reaches & EdgeSet::Top ? in.top : 0.0, reaches & EdgeSet::Leading ? in.leading : 0.0, reaches & EdgeSet::Bottom ? in.bottom : 0.0, reaches & EdgeSet::Trailing ? in.trailing : 0.0}, node.context.direction);
        bounds = Outset(bounds, under);
        // The edges it does not go over are still in the way of what it holds.
        const EdgeInsets beyond = Sided(safe.beyond, node.context.direction);
        const EdgeInsets kept = Sided({reaches & EdgeSet::Top ? 0.0 : beyond.top, reaches & EdgeSet::Leading ? 0.0 : beyond.leading, reaches & EdgeSet::Bottom ? 0.0 : beyond.bottom, reaches & EdgeSet::Trailing ? 0.0 : beyond.trailing}, node.context.direction);
        safe = {Outset(safe.area, under), kept};
        if (node.Spec().TellsWhatItReached()) reached = under;
    }
    PlaceIn(node, bounds, proposal);
    if (reaches) reached = {};
    safe = around;
}

//@own: see Place
void Graph::Impl::PlaceIn(Node& node, const Rect& bounds, const ProposedSize& proposal) {
    node.target = bounds;
    switch (node.model->GetKind()) {
    case Detail::ElementModel::Kind::Leaf: node.target = bounds; break;
    case Detail::ElementModel::Kind::Stack: {
        const std::vector<Rect> frames = node.stack->PlaceSubviews(bounds, proposal);
        const std::vector<ProposedSize> proposals = node.stack->ChildProposals();
        for (std::size_t i = 0; i < node.children.size(); ++i) Place(*node.children[i], Mirrored(frames[i], bounds, node.context.direction), proposals[i]);
        break;
    }
    case Detail::ElementModel::Kind::Layout: {
        Scroller* const scroller = node.Spec().ScrolledBy();
        node.context.under = scroller != nullptr ? Sided(std::exchange(reached, {}), node.context.direction) : EdgeInsets{};
        const std::vector<Placement> placed = node.Spec().Place(bounds, proposal, node.proxies, node.context);
        const Detail::ScrollContext outer = scroll;
        const Detail::SafeArea around = safe;
        const std::optional<EdgeInsets> inset = node.Spec().SafeAreaInset(bounds, node.proxies, node.context);
        if (scroller != nullptr) {
            const auto& view = static_cast<const ScrollViewLayout&>(node.Spec());
            scroll = {scroller, bounds, view.MarginsIn(bounds, node.context), view.Horizontal(), view.Vertical()};
            // Across the way it scrolls the content is still in the safe area (an inference; seam ScrollContentSafeArea: along it, it is given none).
            const EdgeInsets under = Sided(node.context.under, node.context.direction), margins = Sided(scroll.margins, node.context.direction);
            if (!view.Horizontal()) safe = {{bounds.x + margins.leading, 0.0, bounds.width - margins.leading - margins.trailing, 0.0}, {0.0, under.leading, 0.0, under.trailing}};
            else if (!view.Vertical()) safe = {{0.0, bounds.y + margins.top, 0.0, bounds.height - margins.top - margins.bottom}, {under.top, 0.0, under.bottom, 0.0}};
        }
        for (std::size_t i = 0; i < node.children.size() && i < placed.size(); ++i) {
            node.children[i]->shown = placed[i].shown;
            if (inset && i == 0) {
                // The inset adds to what already lies beyond the edges it meets.
                const EdgeInsets own = Sided(*inset, node.context.direction), met = Met(bounds, around);
                safe = {Outset(bounds, {-own.top, -own.leading, -own.bottom, -own.trailing}), {own.top + met.top, own.leading + met.leading, own.bottom + met.bottom, own.trailing + met.trailing}};
            }
            if (placed[i].shown) Place(*node.children[i], Mirrored(placed[i].frame, bounds, node.context.direction), placed[i].proposal);
            if (scroller == nullptr) safe = around;
        }
        safe = around;
        const EdgeInsets margins = Sided(scroll.margins, node.context.direction);
        scroll = outer;
        if (scroller != nullptr && !placed.empty()) {
            const Point before = scroller->Position();
            const Size shows{std::max(bounds.width - margins.leading - margins.trailing, 0.0), std::max(bounds.height - margins.top - margins.bottom, 0.0)};
            if (const std::optional<Size> was = std::exchange(node.shows, shows); relative && (!was || was->width != shows.width || was->height != shows.height)) unsettled = true;
            scroller->SetMargins(margins);
            scroller->SetGeometry(shows,
                                  {placed.front().frame.width, placed.front().frame.height}, {margins.leading, margins.top});
            unsettled = unsettled || scroller->Position().x != before.x || scroller->Position().y != before.y;
        }
        break;
    }
    case Detail::ElementModel::Kind::Geometry: PlaceContent(node, bounds); break;
    case Detail::ElementModel::Kind::Lazy: PlaceLazy(node, bounds); break;
    default:
        if (node.model->GetKind() == Detail::ElementModel::Kind::Matched) node.answered = proposal;
        if (node.model->GetKind() == Detail::ElementModel::Kind::Effect) {
            const auto& effect = static_cast<const Detail::EffectModel&>(*node.model);
            if (effect.drawing == Detail::EffectModel::Drawing::Extend) {
                node.beyond = Met(bounds, safe);
                if (const double top = effect.values.front(); top > 0.0 && std::abs(bounds.y - top) < kSameEdge) node.beyond.top += top;
            }
        }
        for (auto& child : node.children) Place(*child, bounds, proposal);
        break;
    }
}

//@own: a leaf's frame and values, and an effect's, move to their new targets: with the layout's animation if it has one, else at once; a leaving subtree keeps its targets
void Graph::Impl::MoveToTargets(Node& node) {
    const Below below(*this, node);
    node.within.reset();
    if (!node.shown) {
        // Shown again, it begins where it is put.
        const auto forget = [](auto& self, Node& n) -> void {
            n.frame.clear(), n.values.clear();
            for (auto& child : n.children) self(self, *child);
        };
        forget(forget, node);
        return;
    }
    for (auto& child : node.children) MoveToTargets(*child);
    const bool leaf = node.model->GetKind() == Detail::ElementModel::Kind::Leaf, effect = node.model->GetKind() == Detail::ElementModel::Kind::Effect;
    if (!leaf && !effect && node.model->GetKind() != Detail::ElementModel::Kind::Matched) return;
    const Rect& at = node.matched ? *node.matched : node.target;
    const std::vector<double> frame{at.x, at.y, at.width, at.height};
    const bool extends = effect && static_cast<const Detail::EffectModel&>(*node.model).drawing == Detail::EffectModel::Drawing::Extend;
    const std::vector<double> values = leaf ? static_cast<const Detail::LeafModel&>(*node.model).options.values
                                       : extends ? std::vector<double>{node.beyond.top, node.beyond.leading, node.beyond.bottom, node.beyond.trailing}
                                       : effect ? static_cast<const Detail::EffectModel&>(*node.model).Values()
                                                : std::vector<double>{};
    if (leaf && !std::ranges::equal(node.frame, frame, {}, &AnimatedValue::Target)) node.change = change;
    auto move = [&](std::vector<AnimatedValue>& springs, const std::vector<double>& targets) {
        if (springs.size() != targets.size()) {
            springs.clear();
            for (double t : targets) springs.emplace_back(t);
            return;
        }
        for (std::size_t i = 0; i < targets.size(); ++i) {
            if (targets[i] == springs[i].Target()) continue;
            if (layoutAnimation.Animates()) {
                springs[i].SetTarget(targets[i], layoutAnimation.Value());
            } else {
                springs[i].Jump(targets[i]);
            }
        }
    };
    move(node.frame, frame);
    move(node.values, values);
}

//@own: every spring of a node and below moves; a leaving child whose phase value settled is dropped and released
void Graph::Impl::AdvanceNode(Node& node, double seconds) {
    for (AnimatedValue& s : node.frame) s.Advance(seconds);
    for (AnimatedValue& s : node.values) s.Advance(seconds);
    for (AnimatedValue& s : node.edges) s.Advance(seconds);
    if (node.phaseValue) node.phaseValue->Advance(seconds);
    for (AnimatedValue& s : node.moved) s.Advance(seconds);
    if (node.ticks) node.ticks = static_cast<const Detail::ListenerModel&>(*node.model).listener.frame(now);
    for (auto& child : node.children) AdvanceNode(*child, seconds);
    for (auto& child : node.leavingChildren) AdvanceNode(*child, seconds);
    for (auto it = node.leavingChildren.begin(); it != node.leavingChildren.end();) {
        if (!(*it)->Transitioning()) {
            Drop(**it);
            it = node.leavingChildren.erase(it);
        } else {
            ++it;
        }
    }
}

//@own: the graph of a root view in an environment; nothing is built before the first Update
Graph::Graph(Element root, EnvironmentValues environment) : impl_(std::make_unique<Impl>()) {
    impl_->rootElement = std::move(root);
    impl_->environment = std::move(environment);
}

//@own: the views told they go, what other threads wrote dropped, the tree released
Graph::~Graph() {
    impl_->consumer = nullptr;
    if (impl_->root) impl_->Drop(*impl_->root), impl_->RunActions();
    impl_->mail->Close();
}

//@own: see the header
void Graph::SetWake(std::function<void()> wake) { impl_->mail->SetWake(std::move(wake)); }

//@own: see the header
bool Graph::NeedsUpdate() const {
    return impl_->needsUpdate || impl_->mail->Waiting();
}

//@own: builds the tree the first time; then re-runs the dirty views' bodies, top down, in the transaction of their writes
void Graph::Update() {
    Impl& g = *impl_;
    g.mail->Own();
    g.mail->Deliver();
    g.transaction = std::move(g.pending);
    g.pending = Transaction{};
    if (!g.root) {
        g.root = g.Make(*g.rootElement, 0, g.environment);
    } else if (g.root->dirty && g.root->instance) {
        g.RunBody(*g.root);
    } else {
        g.VisitDirty(*g.root);
    }
    g.needsUpdate = false;
    if (g.transaction.animation.Animates()) g.layoutAnimation = g.transaction.animation, g.change = std::make_shared<const Transaction>(g.transaction);
    g.transaction = Transaction{};
}

//@own: the tree sized and placed until it stays
void Graph::Impl::Settle(Size size) {
    const ProposedSize proposal{size.width, size.height};
    // What a lazy stack measured while it was placed may give it another length, and a shorter content moves its scroll view.
    for (int turn = 0; turn < 10; ++turn) {
        RefreshStacks(*root, std::nullopt, size);
        unsettled = false;
        safe = {{0.0, 0.0, size.width, size.height}, covered};
        const Size fits = root->SizeThatFits(proposal);
        Place(*root, {0.0, 0.0, fits.width, fits.height}, proposal);
        if (!unsettled) break;
    }
    safe = {};
}

//@own: see the header
void Graph::SetCovered(const EdgeInsets& covered) { impl_->covered = covered; }

//@own: proposes the available size to the root, places it at the origin and moves the leaves to their frames
Size Graph::Layout(Size available) {
    Impl& g = *impl_;
    if (!g.root) return {};
    g.available = available;
    g.Settle(available);
    if (std::exchange(g.scrollsTo, false)) g.ScrollToTargets(*g.root);
    const Size size{g.root->target.width, g.root->target.height};
    g.Match();
    g.MoveToTargets(*g.root);
    g.Aim();
    g.layoutAnimation = Animation::None(), g.change.reset();
    if (g.observes) g.TellPreferences(*g.root);
    g.RunActions();
    return size;
}

//@re D SwiftUICore sub_190B1F0E4
bool Graph::FollowScroll() {
    Impl& g = *impl_;
    if (!g.root) return false;
    bool changed = false;
    g.unsettled = false;
    auto follow = [&](auto& self, Node& node) -> void {
        if (!node.shown) return;
        if (node.model->GetKind() == Detail::ElementModel::Kind::Lazy && g.LazyMoved(node)) {
            g.scroll = node.lazy->scroll, g.safe = node.lazy->safe;
            g.PlaceLazy(node, node.target);
            g.scroll = {}, g.safe = {};
            g.MoveToTargets(node);
            changed = true;
            return;
        }
        for (std::size_t i = 0; i < node.children.size(); ++i) self(self, *node.children[i]);
    };
    follow(follow, *g.root);
    // A view that is where another is may be in a scroll view of its own.
    if (g.unsettled || g.follows) Layout(g.available), changed = changed || g.follows;
    else g.Aim();
    g.RunActions();
    return changed;
}

//@own: the host clock moves every spring, drops the removed nodes whose exit ended, then runs the scheduled actions now due
void Graph::Advance(double seconds) {
    Impl& g = *impl_;
    if (seconds > 0.0) g.now += seconds;
    if (g.root) g.AdvanceNode(*g.root, seconds);
    std::vector<Impl::Scheduled> due;
    for (auto it = g.scheduled.begin(); it != g.scheduled.end();) {
        if (it->at <= g.now) {
            due.push_back(std::move(*it));
            it = g.scheduled.erase(it);
        } else {
            ++it;
        }
    }
    std::stable_sort(due.begin(), due.end(), [](const Impl::Scheduled& a, const Impl::Scheduled& b) { return a.at < b.at; });
    for (Impl::Scheduled& run : due) {
        Transaction transaction;
        transaction.animation = Animation::Default();
        WithTransaction(transaction, run.action);
    }
    g.RunActions();
}

//@own: see the header
double Graph::Now() const {
    return impl_->now;
}

//@own: a run kept until the host time reaches its time
std::uint64_t Graph::Schedule(double delay, std::function<void()> action) {
    Impl& g = *impl_;
    const std::uint64_t handle = g.nextHandle++;
    g.scheduled.push_back({handle, g.now + delay, std::move(action)});
    return handle;
}

//@own: forgets a run that has not run
void Graph::CancelScheduled(std::uint64_t handle) {
    auto& runs = impl_->scheduled;
    runs.erase(std::remove_if(runs.begin(), runs.end(), [handle](const Impl::Scheduled& run) { return run.handle == handle; }),
               runs.end());
}

//@own: see the header
void Graph::SetTransitionConsumer(std::function<void(const TransitionEvent&)> consumer) {
    impl_->consumer = std::move(consumer);
}

//@own: whether any spring has not settled, leaving nodes' included, or a view wants the clock's next turn
bool Graph::Animating() const {
    if (!impl_->root) return false;
    auto moving = [](auto& self, const Node& node) -> bool {
        if (node.ticks) return true;
        for (const AnimatedValue& s : node.frame)
            if (!s.Settled()) return true;
        for (const AnimatedValue& s : node.values)
            if (!s.Settled()) return true;
        if (std::ranges::any_of(node.edges, [](const AnimatedValue& s) { return !s.Settled(); })) return true;
        if (node.Transitioning()) return true;
        if (!node.leavingChildren.empty()) return true;
        for (const auto& child : node.children)
            if (self(self, *child)) return true;
        return false;
    };
    return moving(moving, *impl_->root);
}

namespace {

//@own: what two rectangles have in common, empty where they do not meet
Rect Common(const Rect& a, const Rect& b) {
    const double x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(std::min(a.x + a.width, b.x + b.width) - x, 0.0), std::max(std::min(a.y + a.height, b.y + b.height) - y, 0.0)};
}

//@own: a node's z index: what it was given, else that of a view's body, which is a trait of the view
double ZIndexOf(const Node& node) {
    if (node.zIndex) return *node.zIndex;
    return node.model->GetKind() == Detail::ElementModel::Kind::Composite && !node.children.empty() ? ZIndexOf(*node.children.front()) : 0.0;
}

// A lazy stack's headers and footers are drawn over its rows whatever their z index.
//@re D SwiftUICore DynamicContainerInfo.updateValue
std::vector<const Node*> DrawOrder(const Node& node) {
    std::vector<const Node*> out;
    for (const auto& child : node.leavingChildren) out.push_back(child.get());   // in the order they were removed
    for (const auto& child : node.children)
        if (child->shown) out.push_back(child.get());
    std::stable_sort(out.begin(), out.end(), [](const Node* a, const Node* b) {
        if (a->layer != b->layer) return a->layer < b->layer;
        const double za = ZIndexOf(*a), zb = ZIndexOf(*b);
        if (za != zb) return za < zb;
        if (a->leaving || b->leaving) return a->leaving && !b->leaving;
        return a->position < b->position;
    });
    return out;
}

//@re D SwiftUICore _ScaleEffect
DrawTransform ScaleOf(double x, double y) {
    constexpr double kLeast = 0x1.6a09e667f3bcdp-511;   // a scale of nothing is one that has a way back
    return {x == 0.0 ? kLeast : x, 0.0, 0.0, y == 0.0 ? kLeast : y};
}

// A point `front` behind the turn's own is turned about the axis, then seen from 1 / `nearness` away.
//@re D SwiftUICore _Rotation3DEffect.Data.transform
DrawTransform Rotation3D(double angle, double x, double y, double z, double front, double nearness) {
    const double length = std::sqrt(x * x + y * y + z * z);
    if (length == 0.0 || !std::isfinite(nearness)) return {};
    x /= length, y /= length, z /= length;
    const double c = std::cos(angle), s = std::sin(angle), k = 1.0 - c, at = -front;
    return {c + x * x * k, x * y * k + z * s, x * y * k - z * s, c + y * y * k, at * (x * z * k + y * s), at * (y * z * k - x * s),
            -(x * z * k - y * s) * nearness, -(y * z * k + x * s) * nearness, 1.0 - at * (c + z * z * k) * nearness};
}

//@re D SwiftUICore DefaultGeometryEffectProvider.resolve
double Across(double anchor, LayoutDirection direction) { return direction == LayoutDirection::RightToLeft ? 1.0 - anchor : anchor; }

// Seen in a mirror it turns the other way.
//@re D SwiftUICore _RotationEffect
DrawTransform Turned(double radians, LayoutDirection direction) {
    const double turn = direction == LayoutDirection::RightToLeft ? -radians : radians, c = std::cos(turn), s = std::sin(turn);
    return {c, s, -s, c};
}

// The effect's matrix about its anchor, a point of the frame's own size.
//@re D SwiftUICore _ScaleEffect
DrawTransform TransformOf(const Detail::EffectModel& effect, const std::vector<AnimatedValue>& values, const Rect& frame, LayoutDirection direction) {
    const auto about = [&](std::size_t anchor, DrawTransform t) { return t.About({frame.x + Across(values[anchor].Value(), direction) * frame.width, frame.y + values[anchor + 1].Value() * frame.height}); };
    if (effect.geometry == Detail::EffectModel::Geometry::Scale) return about(2, ScaleOf(values[0].Value(), values[1].Value()));
    if (effect.geometry == Detail::EffectModel::Geometry::Rotation3D) {
        std::array<double, 8> v{};
        for (std::size_t i = 0; i < v.size(); ++i) v[i] = values[i].Value();
        DrawTransform t = Rotation3D(v[0], v[1], v[2], v[3], v[6], v[7] / std::max(frame.width, frame.height));
        if (direction == LayoutDirection::RightToLeft) t = {t.a, -t.b, -t.c, t.d, -t.tx, t.ty, -t.g, t.h, t.i};
        return about(4, t);
    }
    return about(1, Turned(values[0].Value(), direction));
}

} // namespace

//@re D SwiftUICore OpacityTransition.body(content:phase:)
double ShownOpacity(const DrawItem& item) { return item.opacity * std::clamp(1.0 - std::abs(item.phaseValue), 0.0, 1.0); }

//@own: the leaves in tree order, as they are now, each with its transition phase and its glass tags
DrawList Graph::Draw() const {
    DrawList list;
    if (!impl_->root) return list;
    struct Phase {
        TransitionPhase phase = TransitionPhase::Identity;
        double value = 0.0;
        bool leaving = false;
        double opacity = 1.0;
        std::optional<DrawClip> clip = std::nullopt;
        Point scrolled{};
        std::optional<Rect> viewport = std::nullopt;
        std::shared_ptr<const ResponderLink> responders = nullptr;
        std::shared_ptr<const AccessibilityLink> accessibility = nullptr;
        bool hits = true, enabled = true;
        std::optional<DrawTransform> transform = std::nullopt;
        std::optional<DrawClip> outer = std::nullopt;
        std::shared_ptr<const Transaction> change = nullptr;
        // `transform` and `outer` are of all that is around, for the pointer; these are what it is drawn in.
        std::shared_ptr<const DrawEffect> effect = nullptr;
        DrawSpace within = {};
        bool joins = false;              // the last thing around is the innermost effect, which another of its kind may join
        DrawList* list = nullptr;        // where what is drawn goes: the list, or a mask's
        DrawList* mask = nullptr;        // the innermost mask's
    };
    const auto enter = [](Phase& phase, DrawEffect effect) {
        effect.space = std::exchange(phase.within, {});
        if (effect.Shared()) effect.opacity = std::exchange(phase.opacity, 1.0);
        effect.around = std::move(phase.effect);
        phase.effect = std::make_shared<const DrawEffect>(std::move(effect));
    };
    // What cuts it here is outside what comes, and nothing inside is measured against it.
    const auto leave = [&](Phase& phase, std::uint64_t node) {
        phase.joins = false;
        if (!phase.clip && !phase.viewport) return;
        const DrawClip cutting = phase.clip && phase.viewport ? DrawClip{Common(phase.clip->frame, *phase.viewport), phase.clip->cornerRadius} : phase.viewport ? DrawClip{*phase.viewport, 0.0} : *phase.clip;
        if (!phase.within.Plain()) enter(phase, {.node = node, .frame = cutting.frame});
        phase.within.clip = cutting;
        if (!phase.transform) phase.outer = cutting, phase.transform = DrawTransform{};
        phase.clip.reset(), phase.viewport.reset();
    };
    const auto cut = [&](Phase& phase, const Rect& at, double corner, std::uint64_t node) {
        const double radius = std::min(corner, std::min(at.width, at.height) * 0.5);
        // Corners cut by another clip are cut in a picture of their own.
        const auto whole = [](const Rect& r, const Rect& in, double by) { return r.x >= in.x + by && r.y >= in.y + by && r.x + r.width <= in.x + in.width - by && r.y + r.height <= in.y + in.height - by; };
        constexpr double kCorner = 0.3;   // more than 1 - 1 / sqrt(2): how far into a rectangle its round corner comes
        if (phase.clip && (phase.clip->cornerRadius > 0.0 || radius > 0.0) && !whole(at, phase.clip->frame, phase.clip->cornerRadius * kCorner)) leave(phase, node);
        phase.joins = false;
        phase.clip = DrawClip{phase.clip ? Common(at, phase.clip->frame) : at, radius};
    };
    const auto turn = [&](Phase& phase, const DrawTransform& own, std::uint64_t node, double blur = 0.0) {
        if (own == DrawTransform{} && blur <= 0.0) return;
        leave(phase, node);
        phase.transform = phase.transform ? phase.transform->After(own) : own;
        phase.within.transform = phase.within.transform ? phase.within.transform->After(own) : own;
        if (blur > 0.0) phase.within.blur = std::hypot(phase.within.blur, blur);
    };
    // Filters one in another are one list, and of two blend modes the inner one stands.
    const auto draw = [&](Phase& phase, DrawEffect effect) {
        const bool plain = phase.joins && phase.effect && phase.effect->kind == effect.kind && phase.within.Plain() && !phase.clip && !phase.viewport;
        if (plain && effect.kind == DrawEffect::Kind::Filters) {
            DrawEffect all = *phase.effect;
            all.filters.insert(all.filters.begin(), effect.filters.begin(), effect.filters.end());
            phase.effect = std::make_shared<const DrawEffect>(std::move(all));
        } else if (plain && effect.kind == DrawEffect::Kind::Blend) {
            DrawEffect inner = *phase.effect;
            inner.blend = effect.blend;
            phase.effect = std::make_shared<const DrawEffect>(std::move(inner));
        } else {
            leave(phase, effect.node);
            enter(phase, std::move(effect));
        }
        phase.joins = true;
    };
    // A leaf that only the pointer meets.
    const auto place = [](DrawItem& item, const Phase& phase) {
        item.leaving = phase.leaving, item.responders = phase.responders, item.hits = phase.hits, item.viewport = phase.viewport;
        item.transform = phase.transform, item.outerClip = phase.outer;
        item.effect = phase.effect, item.within = phase.within;
    };
    auto collect = [&](auto& self, const Node& node, Phase inherited) -> void {
        Phase phase = inherited;
        if (node.model->GetKind() == Detail::ElementModel::Kind::Layout)
            if (node.Spec().ScrolledBy() != nullptr) {
                const Rect shows{node.target.x + phase.scrolled.x, node.target.y + phase.scrolled.y, node.target.width, node.target.height};
                phase.viewport = phase.viewport ? Common(*phase.viewport, shows) : shows;
                const Point by = ScrolledBy(node);
                phase.scrolled.x += by.x, phase.scrolled.y += by.y;
            }
        if (node.transitions && node.transition) {
            const std::vector<Transition::Part>& parts = node.transition->Parts();
            for (std::size_t i = parts.size(); i-- > 0;) {
                const double a = node.moved[2 * i].Value(), b = node.moved[2 * i + 1].Value();
                const double along = node.context.direction == LayoutDirection::RightToLeft ? -a : a;
                const Rect frame{node.target.x + phase.scrolled.x, node.target.y + phase.scrolled.y, node.target.width, node.target.height};
                switch (parts[i].effect) {
                case Transition::Effect::Opacity: phase.opacity *= std::clamp(a, 0.0, 1.0); break;
                case Transition::Effect::Offset: phase.scrolled.x += along, phase.scrolled.y += b; break;
                case Transition::Effect::Move: phase.scrolled.x += along * frame.width, phase.scrolled.y += b * frame.height; break;
                case Transition::Effect::Scale: turn(phase, ScaleOf(a, b).About({frame.x + Across(parts[i].anchor.x, node.context.direction) * frame.width, frame.y + parts[i].anchor.y * frame.height}), node.id); break;
                case Transition::Effect::Blur:
                    if (a > 0.0) turn(phase, {}, node.id, a);
                    break;
                case Transition::Effect::Reveal:
                    if (a == 1.0) break;
                    cut(phase, {frame.x, frame.y, frame.width, std::max(frame.height * a, 0.0)}, 0.0, node.id);
                    break;
                }
            }
        } else if (node.transitions) {
            // Of two that fade, one inside the other, the leaves carry the phase of the one that is further, and are drawn through both.
            const double own = node.phaseValue ? node.phaseValue->Value() : TransitionPhaseValue(node.phase);
            const bool outer = std::abs(phase.value) > std::abs(own) || (own == 0.0 && node.phase == TransitionPhase::Identity);
            if (const double less = outer ? own : phase.value; less != 0.0) phase.opacity *= std::clamp(1.0 - std::abs(less), 0.0, 1.0);
            if (!outer) phase.phase = node.phase, phase.value = own;
        }
        phase.leaving = inherited.leaving || node.leaving;
        if (node.leaving) phase.change = node.change;
        if (node.model->GetKind() == Detail::ElementModel::Kind::Effect && node.frame.size() == 4) {
            const auto& effect = static_cast<const Detail::EffectModel&>(*node.model);
            if (effect.visual) {
                const VisualEffect visual = Impl::VisualOf(node);
                const bool mirrored = node.context.direction == LayoutDirection::RightToLeft;
                phase.scrolled.x += mirrored ? -visual.offsetX : visual.offsetX, phase.scrolled.y += visual.offsetY;
                const Rect at{node.frame[0].Value() + phase.scrolled.x, node.frame[1].Value() + phase.scrolled.y, node.frame[2].Value(), node.frame[3].Value()};
                const auto about = [&](UnitPoint anchor, DrawTransform t) { return t.About({at.x + Across(anchor.x, node.context.direction) * at.width, at.y + anchor.y * at.height}); };
                if (visual.rotation != 0.0) turn(phase, about(visual.rotationAnchor, Turned(visual.rotation * std::numbers::pi / 180.0, node.context.direction)), node.id);
                if (visual.scaleX != 1.0 || visual.scaleY != 1.0) turn(phase, about(visual.scaleAnchor, ScaleOf(visual.scaleX, visual.scaleY)), node.id);
                phase.opacity *= std::clamp(visual.opacity, 0.0, 1.0);
                if (visual.blur > 0.0) turn(phase, {}, node.id, visual.blur);
                std::vector<ColorFilter> filters;
                for (const ColorFilter& filter : {ColorFilter{ColorFilter::Kind::Saturation, std::max(visual.saturation, 0.0)}, ColorFilter{ColorFilter::Kind::Brightness, visual.brightness},
                                                  ColorFilter{ColorFilter::Kind::Contrast, visual.contrast}, ColorFilter{ColorFilter::Kind::Grayscale, visual.grayscale},
                                                  ColorFilter{ColorFilter::Kind::HueRotation, visual.hueRotation * std::numbers::pi / 180.0}})
                    if (!Identity(filter)) filters.push_back(filter);
                if (!filters.empty()) draw(phase, {.kind = DrawEffect::Kind::Filters, .node = node.id, .filters = std::move(filters), .frame = at});
            }
            if (effect.opacity) phase.opacity *= node.values.front().Value();
            // One blur in another spreads as far as both; what cuts it cuts it blurred.
            if (const double radius = effect.blur ? std::max(node.values.front().Value(), 0.0) : 0.0; radius > 0.0) turn(phase, {}, node.id, radius);
            if (effect.clip) {
                const Rect r{node.frame[0].Value() + phase.scrolled.x, node.frame[1].Value() + phase.scrolled.y, node.frame[2].Value(), node.frame[3].Value()};
                cut(phase, r, *effect.clip, node.id);
            }
            if (effect.geometry != Detail::EffectModel::Geometry::None) {
                const DrawTransform own = TransformOf(effect, node.values, {node.frame[0].Value() + phase.scrolled.x, node.frame[1].Value() + phase.scrolled.y, node.frame[2].Value(), node.frame[3].Value()}, node.context.direction);
                turn(phase, own, node.id);
            }
            using Drawing = Detail::EffectModel::Drawing;
            using Kind = DrawEffect::Kind;
            const Rect whole{node.frame[0].Value() + phase.scrolled.x, node.frame[1].Value() + phase.scrolled.y, node.frame[2].Value(), node.frame[3].Value()};
            std::vector<double> v;
            if (effect.drawing != Drawing::None)
                for (const AnimatedValue& each : node.values) v.push_back(each.Value());
            switch (effect.drawing) {
            case Drawing::None: break;
            case Drawing::Shadow: draw(phase, {.kind = Kind::Shadow, .node = node.id, .shadow = {Components::ColorOfAnimatable(std::span(v).first(4)), std::max(v[4], 0.0), v[5], v[6]}, .frame = whole}); break;
            case Drawing::Filter: {
                ColorFilter filter{effect.filter, effect.filter == ColorFilter::Kind::Multiply || v.empty() ? 1.0 : v[0]};
                if (effect.filter == ColorFilter::Kind::Multiply) filter.color = Components::ColorOfAnimatable(v);
                if (!Identity(filter)) draw(phase, {.kind = Kind::Filters, .node = node.id, .filters = {filter}, .frame = whole});
                break;
            }
            case Drawing::Blend:
                if (effect.blend != BlendMode::Normal) draw(phase, {.kind = Kind::Blend, .node = node.id, .blend = effect.blend, .frame = whole});
                break;
            case Drawing::Group: draw(phase, {.kind = Kind::Group, .node = node.id, .frame = whole}); break;
            case Drawing::Extend: draw(phase, {.kind = Kind::Extend, .node = node.id, .beyond = {v[0], v[1], v[2], v[3]}, .frame = whole}); break;
            case Drawing::Mask: {
                auto mask = std::make_shared<DrawList>();
                phase.mask = mask.get();
                draw(phase, {.kind = Kind::Mask, .node = node.id, .mask = mask, .frame = whole});
                break;
            }
            case Drawing::MaskContent:
                // Drawn from nothing: what is around the masked view is around both.
                phase = Phase{.scrolled = phase.scrolled, .hits = false, .list = phase.mask};
                break;
            }
        }
        if (node.model->GetKind() == Detail::ElementModel::Kind::Responder) {
            const std::shared_ptr<const Responder>& responder = static_cast<const Detail::ResponderModel&>(*node.model).responder;
            const Rect frame{node.target.x + phase.scrolled.x, node.target.y + phase.scrolled.y, node.target.width, node.target.height};
            phase.joins = false;
            if (responder->accessibility) phase.accessibility = std::make_shared<const AccessibilityLink>(AccessibilityLink{node.id, frame, responder->accessibility, phase.accessibility, phase.transform, phase.viewport});
            else if (responder->hits) phase.hits = phase.hits && *responder->hits;
            else if (responder->enabled) phase.enabled = phase.enabled && *responder->enabled;
            else if (responder->shape) {
                // Behind what the view draws, so that a control in it has its press.
                DrawItem item{node.id, "ContentShape", frame, {}, nullptr, TransitionPhase::Identity, 0.0, false, {}};
                place(item, phase), item.accessibility = phase.accessibility;
                if (phase.responders) phase.list->push_back(std::move(item));
            } else {
                phase.responders = std::make_shared<const ResponderLink>(ResponderLink{node.id, frame, responder, phase.enabled, phase.responders, phase.transform, phase.effect, phase.within});
                if (responder->accepts) {
                    DrawItem item{node.id, "DropDestination", frame, {}, nullptr, TransitionPhase::Identity, 0.0, false, {}};
                    place(item, phase), item.drops = true;
                    phase.list->push_back(std::move(item));
                }
            }
        }
        if (node.model->GetKind() == Detail::ElementModel::Kind::Leaf && node.frame.size() == 4) {
            const auto& options = static_cast<const Detail::LeafModel&>(*node.model).options;
            DrawItem item{node.id, options.kind,
                          {node.frame[0].Value() + phase.scrolled.x, node.frame[1].Value() + phase.scrolled.y, node.frame[2].Value(), node.frame[3].Value()},
                          {}, options.payload, TransitionPhase::Identity, 0.0, false, {}};
            for (const AnimatedValue& s : node.values) item.values.push_back(s.Value()), item.targets.push_back(s.Target());
            item.phase = phase.phase;
            item.phaseValue = phase.value;
            item.leaving = phase.leaving;
            item.glass = node.environment.Get<GlassItemTagsKey>();
            item.tint = node.environment.Get<TintKey>();
            item.input = options.input, item.responders = phase.responders, item.hits = phase.hits;
            item.describe = options.describe, item.accessibility = phase.accessibility;
            item.rightToLeft = node.context.direction == LayoutDirection::RightToLeft;
            item.mirrored = options.mirrors && item.rightToLeft;
            item.settled = {node.frame[2].Target(), node.frame[3].Target()};
            item.settledAt = {node.frame[0].Target() + phase.scrolled.x, node.frame[1].Target() + phase.scrolled.y};
            item.change = phase.leaving ? phase.change : node.change;
            item.opacity = phase.opacity, item.blur = phase.within.blur, item.clip = phase.clip;
            item.transform = phase.transform, item.outerClip = phase.outer;
            item.effect = phase.effect, item.within = phase.within;
            // A leaf wholly in what its scroll view shows is not cut by it.
            if (const std::optional<Rect>& port = item.viewport = phase.viewport; port) {
                const Rect& f = item.frame;
                if (item.clip && item.clip->cornerRadius > 0.0 && Common(item.clip->frame, *port) != item.clip->frame) {
                    // The corners go with what is scrolled, not with what shows of it.
                    Phase own = phase;
                    own.clip.reset(), leave(own, node.id), enter(own, {.node = node.id, .frame = item.frame});
                    item.effect = own.effect, item.within = own.within;
                } else if (f.x < port->x || f.y < port->y || f.x + f.width > port->x + port->width || f.y + f.height > port->y + port->height)
                    item.clip = item.clip ? DrawClip{Common(item.clip->frame, *port), item.clip->cornerRadius} : DrawClip{*port, 0.0};
            }
            phase.list->push_back(std::move(item));
        }
        for (const Node* child : DrawOrder(node)) self(self, *child, phase);
    };
    collect(collect, *impl_->root, Phase{.list = &list});
    return list;
}

namespace {

//@own: the frames of the nodes with an explicit id, below a node that is moved by `scrolled`
void CollectFrames(const Node& node, Point scrolled, std::map<std::string, Rect>& out) {
    if (node.explicitId) out[*node.explicitId] = {node.target.x + scrolled.x, node.target.y + scrolled.y, node.target.width, node.target.height};
    if (node.model->GetKind() == Detail::ElementModel::Kind::Layout)
        if (node.Spec().ScrolledBy() != nullptr) {
            const Point by = ScrolledBy(node);
            scrolled.x += by.x, scrolled.y += by.y;
        }
    for (const auto& child : node.children)
        if (child->shown) CollectFrames(*child, scrolled, out);
}

} // namespace

//@own: see the header
std::map<std::string, Rect> Graph::Frames() const {
    std::map<std::string, Rect> out;
    if (impl_->root) CollectFrames(*impl_->root, {}, out);
    return out;
}

//@own: how many nodes the tree holds, leaving ones included
std::size_t Graph::NodeCount() const {
    if (!impl_->root) return 0;
    auto count = [](auto& self, const Node& node) -> std::size_t {
        std::size_t n = 1;
        for (const auto& child : node.children) n += self(self, *child);
        for (const auto& child : node.leavingChildren) n += self(self, *child);
        return n;
    };
    return count(count, *impl_->root);
}

//@own: see the header
std::size_t Graph::BodyRuns() const {
    return impl_->bodyRuns;
}

//@own: the nodes depth first, each with its own body count, leaving ones at their draw place
std::vector<NodeRecord> Graph::Nodes() const {
    std::vector<NodeRecord> out;
    if (!impl_->root) return out;
    auto visit = [&out](auto& self, const Node& node, std::size_t depth) -> void {
        std::string type = node.model->GetKind() == Detail::ElementModel::Kind::Leaf
                               ? static_cast<const Detail::LeafModel&>(*node.model).options.kind
                               : std::string(node.model->Type().name());
        out.push_back({node.id, depth, std::move(type), node.bodyRuns});
        for (const Node* child : DrawOrder(node)) self(self, *child, depth + 1);
    };
    visit(visit, *impl_->root, 0);
    return out;
}

//@own: see the header
Element Place(std::string id, std::optional<double> width, std::optional<double> height) {
    LeafOptions leaf;
    leaf.kind = "Place";
    leaf.sizing = [width, height](const ProposedSize& p) { return Size{width.value_or(p.width.value_or(0.0)), height.value_or(p.height.value_or(0.0))}; };
    return Leaf(std::move(leaf)).Id(std::move(id));
}

//@own: see the header
std::map<std::string, Rect> PlacesOf(Element layout, Size offered) {
    Graph graph(std::move(layout));
    graph.Update();
    graph.Layout(offered);
    return graph.Frames();
}

} // namespace Glassier::Runtime
