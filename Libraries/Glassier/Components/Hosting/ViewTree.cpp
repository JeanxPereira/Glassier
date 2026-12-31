#include <Glassier/Components/ViewTree.h>

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Primitives.h>

#include <utility>

namespace Glassier::Components {

// What the root view shares with its host: its content and the setters of its States.
struct ViewTree::Slot {
    Runtime::Element content;
    std::function<void(const HostingEnvironment&)> set = {};
    std::function<void()> renew = {};
    std::optional<MenuRequest> menu = {};
    std::shared_ptr<const std::function<void(MenuRequest)>> present = {};
};

namespace {

// The content under the host's environment, each a State of its own so that a change runs the bodies again.
template <class S>
struct HostedRoot {
    std::shared_ptr<S> slot;
    Runtime::State<HostingEnvironment> environment = HostingEnvironment{};
    Runtime::State<int> revision = 0;

    //@own: the content with the host's values in its environment
    Runtime::Element body() {
        slot->set = [state = std::make_shared<Runtime::State<HostingEnvironment>>(environment)](const HostingEnvironment& next) {
            if (!(**state == next)) *state = next;
        };
        slot->renew = [state = std::make_shared<Runtime::State<int>>(revision)] { *state = **state + 1; };
        return Runtime::Element(slot->content)
            .template Environment<AppearanceKey>(environment->appearance)
            .template Environment<AppearsActiveKey>(environment->appearsActive)
            .template Environment<DisplayScaleKey>(environment->displayScale)
            .template Environment<LabelMeasureKey>(environment->measure)
            .template Environment<ClipboardKey>(environment->clipboard)
            .template Environment<ControlArtKey>(environment->art)
            .template Environment<Runtime::TintKey>(environment->accent ? environment->accent : Runtime::Env<Runtime::TintKey>())
            .template Environment<GlassDiffusionKey>(environment->glassDiffusion)
            .template Environment<Asset::LanguagesKey>(environment->languages)
            .template Environment<Runtime::LayoutDirectionKey>(environment->rightToLeft ? Runtime::LayoutDirection::RightToLeft : Runtime::LayoutDirection::LeftToRight)
            .template Environment<Runtime::SafeAreaInsetsKey>(environment->safeArea)
            .template Environment<OpenWindowKey>(environment->openWindow)
            .template Environment<ReduceMotionKey>(environment->reduceMotion)
            .template Environment<DismissKey>(environment->dismiss)
            .template Environment<MenuPresenterKey>(slot->present);
    }
};

inline constexpr const char* kBounds = "ViewBounds";

//@own: the content over a leaf that has its frame, so that the frame is known while it moves
Runtime::Element Bounded(Runtime::Element content) {
    Runtime::LeafOptions leaf;
    leaf.kind = kBounds;
    leaf.sizing = [](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(0.0), proposal.height.value_or(0.0)}; };
    // One child, so the content of any id is under the same background.
    return Runtime::VStack(Runtime::HorizontalAlignment::Leading, 0.0, std::move(content)).Background(Runtime::Leaf(std::move(leaf)));
}

} // namespace

//@own: the graph over the content under the host's environment
ViewTree::ViewTree(Runtime::Element content, Runtime::EnvironmentValues inherited) : slot_(std::make_shared<Slot>(Slot{std::move(content)})) {
    slot_->present = std::make_shared<const std::function<void(MenuRequest)>>([slot = std::weak_ptr<Slot>(slot_)](MenuRequest request) {
        if (const auto held = slot.lock()) held->menu = std::move(request);
    });
    graph_ = std::make_unique<Runtime::Graph>(Runtime::Element(HostedRoot<Slot>{slot_}), std::move(inherited));
    graph_->Update();
}

//@own: the graph goes with its owner
ViewTree::~ViewTree() = default;
//@own: the graph and what it shares move together
ViewTree::ViewTree(ViewTree&&) noexcept = default;
//@own: the graph and what it shares move together
ViewTree& ViewTree::operator=(ViewTree&&) noexcept = default;

//@own: the root's body waits to run in the animation's transaction
void ViewTree::Show(Runtime::Element content, const Runtime::Animation& animation) {
    slot_->content = std::move(content);
    Runtime::WithAnimation(animation, [this] { slot_->renew(); });
}

//@own: the environment set, the dirty bodies run, the content sized and placed; where nothing was written and the size is the last, it stands
Size ViewTree::Layout(Size offered, const HostingEnvironment& environment) {
    HostingEnvironment told = environment;
    told.covered = {};   // no body reads it
    slot_->set(told);
    if (!(covered_ == environment.covered)) covered_ = environment.covered, graph_->SetCovered(covered_), laid_.reset();
    if (laid_ && !graph_->NeedsUpdate() && laid_->first.width == offered.width && laid_->first.height == offered.height) return laid_->second;
    // A preference's action may write a state: that is laid out in the same frame, once, as an action runs at most twice an update.
    for (int pass = 0; pass < 2 && (pass == 0 || graph_->NeedsUpdate()); ++pass) {
        graph_->Update();
        laid_ = {offered, graph_->Layout(offered)};
    }
    return laid_->second;
}

//@own: the menu, told once
std::optional<MenuRequest> ViewTree::TakeMenu() { return std::exchange(slot_->menu, std::nullopt); }

//@own: see the header
PartsView::PartsView(Runtime::Element content) : tree_(Bounded(std::move(content))) { Refresh(); }

//@own: laid out once, in a size and an environment known from the start
PartsView::PartsView(Runtime::Element content, Size offered, const HostingEnvironment& environment)
    : tree_(Bounded(std::move(content))), environment_(environment), offered_(offered) {
    Refresh();
}

//@own: the description laid out at once, so that its places are known to who asks before the next frame
void PartsView::Show(Runtime::Element content, const Runtime::Animation& animation) {
    tree_.Show(Bounded(std::move(content)), animation);
    changed_ = true;
    Refresh();
}

//@own: see the header
void PartsView::Layout(Size offered, const HostingEnvironment& environment) {
    if (offered.width == offered_.width && offered.height == offered_.height && environment == environment_) return;
    offered_ = offered, environment_ = environment;
    Refresh();
}

//@own: laid out in the size and the environment it has
void PartsView::Refresh() {
    tree_.Layout(offered_, environment_);
    Take();
}

//@own: what the tree draws now, to the router and the bounds
void PartsView::Take() {
    list_ = tree_.Graph().Draw();
    router_.SetList(list_, {});
    replaces_.Take(list_);
    for (const Runtime::DrawItem& item : list_)
        if (item.kind == kBounds) {
            bounds_ = item.frame;
            break;
        }
}

//@own: where the layout has it; empty for a view that is not there
Rect PartsView::Frame(const std::string& id) const {
    const std::map<std::string, Rect> frames = Frames();
    const auto found = frames.find(id);
    return found == frames.end() ? Rect{} : found->second;
}

//@own: the control under the pointer or in its press, then what its handler changed laid out
bool PartsView::OnPointer(Runtime::PointerPhase phase, Point point) {
    const bool told = router_.Pointer(phase, point);
    if (tree_.Graph().NeedsUpdate()) changed_ = true, Refresh();
    if (told && (router_.Pressing() || phase != Runtime::PointerPhase::Move)) changed_ = true;
    return told;
}

//@own: the layout's motions, then the switches' toward what is drawn
void PartsView::Step(double seconds, double time) {
    changed_ = false;
    replaces_.Advance(seconds);
    if (tree_.Graph().Animating()) tree_.Advance(seconds), Take();
    if (tree_.Graph().NeedsUpdate()) Refresh();
    switches_.Step(list_, time);
}

//@own: the parts in the tree's order, the switches over them
void PartsView::Append(Point origin, double scale, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses) const {
    AppendGlassBackgrounds(list_, origin, scale, glasses);
    AppendPrimitives(list_, origin, parts, &replaces_);
    switches_.Append(list_, origin, scale, parts, glasses);
}

} // namespace Glassier::Components
