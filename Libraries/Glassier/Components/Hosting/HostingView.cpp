#include <Glassier/Components/HostingView.h>

#include "HostedLeaf.h"

#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Components/Toolbar.h>

#include <Glassier/Components/ComboBox.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Platform/Locale.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <set>
#include <utility>
#include <vector>

namespace Glassier::Components {

namespace {

// _NSInitializeCGFocusRingStyleForTimeWithMaxOpacity at its end: a radius of 3, an opacity of 0.5. It comes from a radius of 28 and an
// opacity of 0 on a spring (seam FocusRingAnimation: the ring is shown at its end).
//@re D AppKit __NSInitializeCGFocusRingStyleForTimeWithMaxOpacity
constexpr double kRingWidth = 3.0;
//@re D AppKit _NSInitializeCGFocusRingStyleForTime
constexpr double kRingOpacity = 0.5;

// Aqua.car fc 99 3b ff, DarkAqua.car ff ad 25 7f (B G R A).
//@re D AppKit +[NSColor keyboardFocusIndicatorColor]
Color FocusRingColor(Appearance appearance) {
    if (appearance == Appearance::Dark) return {37.0f / 255.0f, 173.0f / 255.0f, 1.0f, 127.0f / 255.0f};
    return {59.0f / 255.0f, 153.0f / 255.0f, 252.0f / 255.0f, 1.0f};
}

} // namespace

//@own: the tree over the content under the host's environment
HostingView::HostingView(Runtime::Element root, std::function<Rect(Size)> frame, Runtime::EnvironmentValues inherited)
    : tree_(std::move(root), std::move(inherited)), frame_(std::move(frame)) {}

//@own: the layers go with their owner
HostingView::~HostingView() = default;

//@own: the graph's wake, called for the process's languages too
void HostingView::SetWake(std::function<void()> wake) {
    languages_ = wake ? Platform::WatchProcessLanguages(wake) : nullptr;
    tree_.Graph().SetWake(std::move(wake));
}

//@own: the environment set, the dirty bodies run, the content sized and placed
void HostingView::Layout(Size body, const HostingEnvironment& environment) {
    accent_ = environment.accent, appearance_ = environment.appearance, active_ = environment.appearsActive;
    router_.SetFullKeyboardAccess(environment.fullKeyboardAccess);
    const Rect frame = frame_ ? frame_(body) : Rect{0.0, 0.0, body.width, body.height};
    HostingEnvironment hosted = environment;
    if (!hosted.art) hosted.art = art_;
    environment_ = hosted;
    const Size laid = tree_.Layout({frame.width, frame.height}, hosted);
    body_ = body, offered_ = {frame.width, frame.height};
    // A view smaller than its frame begins at the leading edge; less than a point is the rounding of a frame made to its size.
    const double room = frame.width - laid.width;
    origin_ = {environment.rightToLeft && room >= 1.0 ? frame.x + room : frame.x, frame.y};
    // A toolbar's groups get their platters (ToolbarPlatterView) as glass leaves after their items.
    list_ = ToolbarPlatters(tree_.Graph().Draw());
    router_.SetList(list_, origin_);
}

//@own: see the header
std::map<std::string, Rect> HostingView::Frames() const {
    std::map<std::string, Rect> frames = tree_.Graph().Frames();
    for (auto& [id, frame] : frames) frame.x += origin_.x, frame.y += origin_.y;
    return frames;
}

// An element out of sight comes into it by its scroll view's least move.
//@own: see the comment
std::vector<Runtime::AccessibilityNode> HostingView::Accessibility(std::uint64_t space, Point corner) {
    Runtime::AccessibilityScene scene;
    scene.list = list_, scene.origin = {origin_.x + corner.x, origin_.y + corner.y}, scene.focused = router_.Focused(), scene.space = space;
    scene.focus = [this](std::uint64_t leaf) { router_.Focus(leaf); };
    scene.reveal = [this](const Rect& frame, const Rect& port) {
        for (const ScrollArea& area : ScrollAreasOf(list_, {})) {
            const Rect &around = area.frame, &room = area.room;
            if (port.x < around.x - 0.5 || port.y < around.y - 0.5 || port.x + port.width > around.x + around.width + 0.5 || port.y + port.height > around.y + around.height + 0.5) continue;
            for (const Axis axis : {Axis::Horizontal, Axis::Vertical}) {
                if (!area.model->Scrolls(axis)) continue;
                const double across = area.model->Mirrored() ? room.x + room.width - frame.x - frame.width : frame.x - room.x;
                const double start = (axis == Axis::Vertical ? frame.y - room.y : across) + area.model->Offset(axis);
                area.model->Reveal(start, start + (axis == Axis::Vertical ? frame.height : frame.width), axis);
            }
            scrollsMove_ = true;
        }
    };
    return Runtime::AccessibilityTree(scene);
}

//@own: an event to the router; a press and a drag always ask for a frame, as a motion may follow them with no state written
bool HostingView::OnPointer(Runtime::PointerPhase phase, Point point, int clicks, Runtime::KeyModifiers modifiers, std::optional<double> now) {
    if (now) now_ = std::max(now_, *now);
    router_.SetTime(now_);
    if (ComboListPointer(list_, origin_, body_, phase, point, now_)) return true;
    const bool told = router_.Pointer(phase, point, clicks, modifiers);
    return tree_.Graph().NeedsUpdate() || (told && (router_.Pressing() || phase != Runtime::PointerPhase::Move));
}

//@own: an open combo box list's keys before the focused control's
bool HostingView::OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    if (ComboListKey(list_, key, phase, now_)) return true;
    return router_.KeyEvent(key, phase, modifiers);
}

//@own: the graph's, for one of its scroll views
ScrollModel::Targets HostingView::ScrollTargets() const {
    return [this](const ScrollModel& model, Point about) { return tree_.Graph().ScrollTargets(model, about); };
}

//@own: the wheel to an open combo box list
bool HostingView::OnScroll(Point point, double lines) { return ComboListScroll(list_, origin_, body_, point, lines, now_); }

// A pan's first move says which way it goes: the leaf on top that takes that way has it to its end, and what scrolled since its beginning is told
// that it was not for it. None for a pan that is left to what scrolls. A leaf that takes one up and down (PansDown) is asked again at each of its
// moves, for what scrolls may have come to an end, and gives it back to what scrolls where it answers no to one.
//@own: see above
std::optional<bool> HostingView::PanLeaf(const Runtime::ScrollEvent& event, double now) {
    using Phase = Runtime::ScrollPhase;
    if (event.phase == Phase::None) return std::nullopt;
    if (event.phase == Phase::Began) panLeaf_.reset(), panFrom_ = event.position, panDown_.reset();
    const auto scrolls = [&] { return ScrolledAt(ScrollAreasOf(list_, origin_), event.position, 0.0, event.points != 0.0 ? event.points : 1.0) != nullptr; };
    if (panLeaf_) {
        Runtime::ScrollEvent told = event;
        told.scrolls = panDown_.value_or(false) && scrolls();
        const auto leaf = std::ranges::find_if(list_, [&](const Runtime::DrawItem& item) { return item.node == *panLeaf_ && item.input; });
        const bool kept = leaf == list_.end() || leaf->input->OnPan(told, now) || !leaf->input->PansDown();
        if (event.phase != Phase::Changed) panLeaf_.reset(), panDown_.reset();
        if (kept || event.phase != Phase::Changed) return true;
        panLeaf_.reset();
        Runtime::ScrollEvent begins = event;
        begins.phase = Phase::Began, begins.points = begins.pointsX = 0.0;
        if (const std::shared_ptr<ScrollModel> model = ScrolledAt(ScrollAreasOf(list_, origin_), event.position, 0.0, event.points)) panned_ = model, model->OnScroll(begins, now);
        return std::nullopt;
    }
    if (event.pointsX == 0.0 && event.points == 0.0) return std::nullopt;
    const bool first = panFrom_.has_value();
    const Point from = first ? *std::exchange(panFrom_, std::nullopt) : event.position;
    if (event.phase == Phase::Ended || event.phase == Phase::Cancelled) return std::nullopt;
    if (first) panDown_ = std::abs(event.pointsX) <= std::abs(event.points);
    const bool down = panDown_.value_or(false);
    if (!first && (!down || event.points == 0.0)) return std::nullopt;
    const Point at{from.x - origin_.x, from.y - origin_.y};
    const auto holds = [&](const Rect& r) { return at.x >= r.x && at.y >= r.y && at.x < r.x + r.width && at.y < r.y + r.height; };
    Runtime::ScrollEvent begins = event;
    begins.phase = Phase::Began, begins.scrolls = down && scrolls();
    for (std::size_t i = list_.size(); i-- > 0;) {
        const Runtime::DrawItem& item = list_[i];
        if (!item.input || (down && !item.input->PansDown()) || !holds(item.frame) || (item.viewport && !holds(*item.viewport)) || !item.input->OnPan(begins, now)) continue;
        panLeaf_ = item.node;
        if (const std::shared_ptr<ScrollModel> model = panned_.lock()) {
            begins.phase = Phase::Cancelled, begins.points = begins.pointsX = 0.0;
            model->OnScroll(begins, now, ScrollTargets()), scrollsMove_ = true;
        }
        panned_.reset(), panBegan_.reset();
        return true;
    }
    return std::nullopt;
}

//@own: see the header
bool HostingView::OnScroll(const Runtime::ScrollEvent& event, double now) {
    if (OnScroll(event.position, event.lines)) return true;
    using Phase = Runtime::ScrollPhase;
    const ScrollModel::Targets targets = ScrollTargets();
    const auto under = [&](Point at, double across, double down) { return ScrolledAt(ScrollAreasOf(list_, origin_), at, across, down); };
    // A wheel has one way to turn: over what takes that as across, it goes across.
    if (event.phase == Phase::None && event.linesX == 0.0 && event.lines != 0.0)
        if (const std::shared_ptr<ScrollModel> across = under(event.position, event.lines, 0.0); across && across->Turns()) {
            Runtime::ScrollEvent turned = event;
            std::swap(turned.linesX, turned.lines);
            across->OnScroll(turned, now, targets), scrollsMove_ = true;
            return true;
        }
    if (const std::optional<bool> taken = PanLeaf(event, now)) return *taken;
    if (event.phase == Phase::None || event.phase == Phase::Began) {
        const std::shared_ptr<ScrollModel> model = event.phase == Phase::None ? under(event.position, event.linesX, event.lines) : under(event.position, event.pointsX, event.points);
        panned_ = event.phase == Phase::Began ? model : nullptr;
        panBegan_ = event.phase == Phase::Began && event.pointsX == 0.0 && event.points == 0.0 ? std::optional(event.position) : std::nullopt;
        if (model) model->OnScroll(event, now, targets), scrollsMove_ = true;
        return model != nullptr;
    }
    // A pan goes on in the container it moved first, wherever its fingers take it.
    std::shared_ptr<ScrollModel> model = panned_.lock();
    if (panBegan_ && (event.pointsX != 0.0 || event.points != 0.0)) {
        const std::shared_ptr<ScrollModel> first = under(*std::exchange(panBegan_, std::nullopt), event.pointsX, event.points);
        if (first != model) {
            Runtime::ScrollEvent begins = event;
            begins.points = begins.pointsX = 0.0;
            if (model) begins.phase = Phase::Cancelled, model->OnScroll(begins, now, targets);
            if (first) begins.phase = Phase::Began, first->OnScroll(begins, now);
            model = first, panned_ = first;
        }
    }
    if (event.phase != Phase::Changed) panned_.reset(), panBegan_.reset();
    if (model) model->OnScroll(event, now, targets), scrollsMove_ = true;
    return model != nullptr;
}

//@own: the scroll views and the leaves there
Runtime::TouchTarget HostingView::Touched(Point point) const {
    const std::vector<ScrollArea> areas = ScrollAreasOf(list_, origin_);
    const std::shared_ptr<ScrollModel> across = ScrolledAt(areas, point, 1.0, 0.0), down = ScrolledAt(areas, point, 0.0, 1.0);
    const auto goes = [](const std::shared_ptr<ScrollModel>& model) { return model && (model->Motion() == Runtime::ScrollMotion::Decelerating || model->Motion() == Runtime::ScrollMotion::Animating); };
    const Runtime::InputRouter::TouchedAt at = router_.Touched(point);
    return {across != nullptr || at.pans, down != nullptr || at.pansDown, goes(across) || goes(down), at.keeps, at.transforms, at.menu};
}

//@own: to the router, at the host's time
bool HostingView::OnTransform(const Runtime::TransformEvent& event, double now) {
    now_ = std::max(now_, now), router_.SetTime(now_);
    return router_.Transform(event);
}

//@own: the layers made on first use
bool HostingView::PrepareLayers(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error) {
    if (leaves_) return true;
    std::shared_ptr<ControlFonts> fonts = ControlFonts::Load(font, symbols, error);
    if (!fonts) return false;
    comboList_ = std::make_unique<ComboListLayers>();
    if (!comboList_->SetFonts(context, font, symbols, error)) return false;
    ring_.SetFonts(context, fonts);
    fonts_ = std::move(fonts), leaves_ = std::make_unique<HostedLeaves>();
    context_ = &context, art_ = ControlArt::Of(symbols);
    return true;
}

//@own: what PrepareLayers made, given back before the context goes
void HostingView::ReleaseLayers() {
    ArrangeSublayers(root_, {});
    if (comboList_) comboList_->Release();
    ring_.Release();
    leaves_.reset(), comboList_.reset(), icons_.Release(), fonts_.reset();
    context_ = nullptr;
}

//@own: the soonest of what waits for a frame
void HostingView::WakeIn(double seconds) { blink_ = std::min(blink_.value_or(seconds), std::max(0.0, seconds)); }

//@own: a field's caret in its blink, which starts over with each change
double HostingView::CaretOpacityOf(const Runtime::DrawItem& item, std::optional<double> time) {
    const TextFieldLook& look = static_cast<const TextFieldInput&>(*item.input).Look();
    if (!time || !look.focused) return 1.0;
    if (caretNode_ != item.node || caretMoves_ != look.model->moves) caretNode_ = item.node, caretMoves_ = look.model->moves, caretSince_ = *time;
    if (look.appearsActive && !look.model->editor.HasSelection()) WakeIn(CaretNextChange(*time - caretSince_));
    return CaretOpacity(*time - caretSince_);
}

//@own: the scrolls and the layout taken to the time, then each leaf of the list in its order, the focus ring and an open list over them
void HostingView::UpdateLayers(Render::LayerContext& layers, Size body, double scale, std::optional<double> time) {
    SetLayerFrame(root_, {0.0, 0.0, body.width, body.height});
    // The scroll containers' positions at this frame, before anything is drawn at them.
    scrollsMove_ = false;
    std::optional<double> knobHides;
    if (time) {
        bool scrolled = false;
        const std::vector<ScrollArea> areas = ScrollAreasOf(list_, origin_);
        const bool dragged = dragScroll_.Step(areas, router_.DragOver(), *time);
        for (const ScrollArea& area : areas) {
            scrolled = area.model->Step(*time, 1.0 / scale) || scrolled;
            scrollsMove_ = scrollsMove_ || area.model->Moving(*time);
            if (const std::optional<double> hide = area.model->HideIn(*time); hide && (!knobHides || *hide < *knobHides)) knobHides = hide;
        }
        if (scrolled) {
            tree_.Graph().FollowScroll();
            list_ = ToolbarPlatters(tree_.Graph().Draw()), router_.SetList(list_, origin_);
        }
        if (dragged) router_.RepeatDrag();
        for (const ScrollArea& area : areas) area.model->Tell(ScrollTargets());
    }
    // The layout's own motions (a frame, an opacity, a transition under an animation) go on from the frame they began at.
    if (time && tree_.Graph().Animating()) {
        tree_.Advance(moved_ ? *time - *moved_ : 0.0);
        moved_ = *time;
        list_ = ToolbarPlatters(tree_.Graph().Draw());
        router_.SetList(list_, origin_);
    } else {
        moved_.reset();
    }
    // A symbol's replace goes on from the frame it began at.
    if (time) replaces_.Advance(replaced_ ? std::max(*time - *replaced_, 0.0) : 0.0), replaces_.Take(list_), replaced_ = *time;
    else replaces_ = {}, replaced_.reset();
    if (time) now_ = *time, ComboListStep(list_, *time);
    if (time) switches_.Step(list_, *time);
    blink_.reset();
    if (knobHides) WakeIn(*knobHides);
    if (const std::optional<double> due = dragScroll_.Due(); time && due) WakeIn(*due - *time);
    if (time)
        if (const std::optional<double> due = router_.Step(*time)) WakeIn(*due - *time);
    if (time)
        for (const Runtime::DrawItem& item : list_)
            if (item.input)
                if (const std::optional<double> wake = item.input->Wake(*time)) WakeIn(*wake - *time);
    const LeafFrame frame{*context_, layers, fonts_, origin_, body, scale, time, now_, switches_, [&](const Runtime::DrawItem& item) { return CaretOpacityOf(item, time); }, appearance_, drawsFormBoxes_, &replaces_};
    std::vector<Render::Layer*> order = leaves_->Update(frame, list_, [&](const Runtime::DrawItem& item) { return item.kind == TitlebarAccessoryKind ? edge_ : icons_.Show(*context_, fonts_->symbols, item, origin_, scale); });
    // An adapting glass's settle timer is a wake like a caret's.
    if (const std::optional<double> due = leaves_->Due()) WakeIn(*due - now_);
    if (const auto ring = active_ ? router_.FocusRing() : std::nullopt) {
        const auto focused = std::ranges::find_if(list_, [&](const Runtime::DrawItem& item) { return router_.Focused() == std::optional<std::uint64_t>(item.node); });
        const TintScope tint(focused != list_.end() ? focused->tint : accent_);
        ControlOverlay part{{ring->frame.x - kRingWidth, ring->frame.y - kRingWidth, ring->frame.width + 2.0 * kRingWidth, ring->frame.height + 2.0 * kRingWidth},
                            ring->cornerRadius + kRingWidth, ChosenAccent(appearance_).value_or(FocusRingColor(appearance_)), kRingOpacity, {}};
        part.ring = kRingWidth;
        if (ring->viewport) CutPart(part, {*ring->viewport});
        ring_.Update(layers, {&part, 1}, {}, body, scale);
        // A layer's transform is about its middle.
        const Runtime::DrawTransform t = ring->transform.value_or(Runtime::DrawTransform{}).About({-body.width * 0.5, -body.height * 0.5});
        const std::array<double, 16> m{t.a, t.b, 0, t.g, t.c, t.d, 0, t.h, 0, 0, 1, 0, t.tx, t.ty, 0, t.i};
        if (ring_.Root().Fields().transform != m) ring_.Root().SetTransform(m);
        order.push_back(&ring_.Root());
    }
    // An open combo box list over everything the view draws.
    if (const std::optional<ComboListPicture> picture = ComboListPictureOf(list_, origin_, body, now_)) {
        const TintScope tint(picture->tint);
        comboList_->Update(layers, *picture, body, scale);
        order.push_back(&comboList_->Root());
    }
    ArrangeSublayers(root_, order);
    leaves_->Reclaim(), icons_.Reclaim();
}

//@own: the focused field's caret
std::optional<Rect> HostingView::CaretFrame() const {
    for (const Runtime::DrawItem& item : list_) {
        const auto* input = dynamic_cast<const TextFieldInput*>(item.input.get());
        if (input == nullptr || router_.Focused() != std::optional<std::uint64_t>(item.node)) continue;
        return input->CaretIn({origin_.x + item.frame.x, origin_.y + item.frame.y, item.frame.width, item.frame.height});
    }
    return std::nullopt;
}

//@own: the asked menu, its point moved from its owner's leaf to the body
std::optional<MenuRequest> HostingView::TakeMenu() {
    std::optional<MenuRequest> request = tree_.TakeMenu();
    if (!request) return request;
    for (const Runtime::DrawItem& item : list_)
        if (request->owner && item.input.get() == request->owner) {
            if (!request->tint) request->tint = item.tint;
            // The owner's points are counted from its right edge when it is mirrored.
            request->rightToLeft = item.mirrored;
            if (item.mirrored) request->at.x = item.frame.width - request->at.x;
            if (item.mirrored && request->below) request->below->x = item.frame.width - request->below->x - request->below->width;
            request->at.x += origin_.x + item.frame.x, request->at.y += origin_.y + item.frame.y;
            if (request->below) request->below->x += origin_.x + item.frame.x, request->below->y += origin_.y + item.frame.y;
            break;
        }
    request->owner = nullptr;
    router_.Pointer(Runtime::PointerPhase::Cancel, {});
    return request;
}

namespace {

//@own: a space moved to another place
void Move(Runtime::DrawSpace& space, Point to) {
    if (space.transform) space.transform = space.transform->About(to);
    if (space.clip) space.clip->frame.x += to.x, space.clip->frame.y += to.y;
}

//@own: a space without the one around it
Runtime::DrawSpace Inside(Runtime::DrawSpace space, const Runtime::DrawSpace& around) {
    if (!around.transform) return space;
    if (space.transform) space.transform = around.transform->Inverse().After(*space.transform);
    space.clip.reset();
    if (space.blur == around.blur) space.blur = 0.0;
    if (space.transform == Runtime::DrawTransform{} && space.blur == 0.0) space.transform.reset();
    return space;
}

//@own: the effects inside another one, moved to another place
std::shared_ptr<const Runtime::DrawEffect> Inside(const Runtime::DrawEffect& effect, const Runtime::DrawEffect* outer, const Runtime::DrawSpace& around, Point to) {
    auto own = std::make_shared<Runtime::DrawEffect>(effect);
    if (effect.around.get() == outer) own->around = nullptr, own->space = Inside(effect.space, around);
    else if (effect.around) own->around = Inside(*effect.around, outer, around, to);
    Move(own->space, to);
    if (effect.mask) {
        auto mask = std::make_shared<Runtime::DrawList>(*effect.mask);
        for (Runtime::DrawItem& item : *mask) {
            item.frame.x += to.x, item.frame.y += to.y;
            if (item.clip) item.clip->frame.x += to.x, item.clip->frame.y += to.y;
            if (item.viewport) item.viewport->x += to.x, item.viewport->y += to.y;
            Move(item.within, to);
            if (item.effect) item.effect = Inside(*item.effect, nullptr, {}, to);
        }
        own->mask = std::move(mask);
    }
    return own;
}

// The leaves of a view that `node` is the modifier of, moved to its corner.
//@re D SwiftUI DragPreview
Runtime::DrawList LeavesOf(const Runtime::DrawList& list, std::uint64_t node, Point corner) {
    Runtime::DrawList items;
    const Point to{-corner.x, -corner.y};
    const auto moved = [&](Rect& r) { r.x += to.x, r.y += to.y; };
    for (const Runtime::DrawItem& item : list) {
        const Runtime::ResponderLink* link = item.responders.get();
        while (link && link->node != node) link = link->around.get();
        if (!link || item.drops) continue;
        Runtime::DrawItem& own = items.emplace_back(item);
        moved(own.frame);
        if (own.clip) moved(own.clip->frame);
        if (own.viewport) moved(*own.viewport);
        // What is around the view is not in its picture; what is inside it is.
        const Runtime::DrawSpace& around = link->within;
        if (own.effect == link->effect) own.effect = nullptr, own.within = Inside(own.within, around);
        else own.effect = Inside(*own.effect, link->effect.get(), around, to);
        Move(own.within, to);
    }
    return items;
}

// How many are dragged, on the corner of the first.
struct DragCount {
    std::size_t count = 0;
    //@re D HIToolbox sub_18F043A50
    Runtime::Element body() const {
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        const auto art = Runtime::Env<ControlArtKey>();
        ControlOverlay text;
        text.text = std::to_string(count), text.pointSize = 12.0, text.color = {1.0f, 1.0f, 1.0f, 1.0f};
        const Color red = (art ? art->SystemColor("systemRedColor", appearance) : std::nullopt).value_or(AccentColor(appearance));
        return TextLine(std::move(text)).Padding(Runtime::EdgeSet::Horizontal, count < 10 ? 0.0 : 6.0).Frame(Runtime::FlexFrameOptions{.minWidth = 18.0, .minHeight = 18.0, .maxHeight = 18.0})
            .Background(Shape(ShapeKind::Capsule, red)).Shadow({0.0f, 0.0f, 0.0f, 0.4f}, 4.0, 0.0, 3.0);
    }
};

// Of a heap or a stack no more than three show, the one pressed among them.
//@re D HIToolbox sub_18F03A790
constexpr std::size_t PileShown = 3;
// How far out of its middle a view of a heap may be, in points and in radians, and its opacity.
//@re D HIToolbox sub_18F03A790
constexpr double PileOff = 6.0, PileTurn = 0.07, PileOpacity = 0.5;
// How far down and to the side each of a stack is from the one before, and how much fainter.
//@re D HIToolbox sub_18F03A380
constexpr double StackStep = 6.0, StackFades = 0.15;
// The shadow of one, and that of several together, which are not opaque.
//@re D HIToolbox sub_18F0412AC
constexpr Runtime::ShadowEffect OneShadow{{0.0f, 0.0f, 0.0f, 0.25f}, 9.0, 0.0, 3.0};
//@re D HIToolbox sub_18F03CE98
constexpr Runtime::ShadowEffect GroupShadow{{0.0f, 0.0f, 0.0f, 0.32f}, 18.0, 0.0, 8.0};
//@re D HIToolbox sub_18F03C9EC
constexpr double GroupOpacity = 0.9;

//@own: a shadow that follows what is in a layer, or none
void SetDragShadow(Render::Layer& layer, const Runtime::ShadowEffect& shadow) {
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    layer.SetShadowColor(black), layer.SetShadowOpacity(shadow.color.a);
    layer.SetShadowOffset(static_cast<float>(shadow.x), static_cast<float>(shadow.y)), layer.SetShadowRadius(static_cast<float>(shadow.radius));
}

} // namespace

// What shows of the others: those that are drawn now, a heap's behind the one pressed. AppKit has a column of rows lower than 22 points for a
// heap; a list here has none so low.
//@re D HIToolbox sub_18F03C9EC
std::unique_ptr<ViewPicture> HostingView::PictureOf(const Runtime::DragLift& lift, const Runtime::DragGroup& group) const {
    if (!fonts_) return nullptr;
    const Point corner{lift.frame.x - origin_.x, lift.frame.y - origin_.y};
    std::vector<ViewPicture::View> views;
    views.push_back({LeavesOf(list_, lift.node, corner), {lift.frame.width, lift.frame.height}});
    std::set<std::uint64_t> taken{lift.node};
    std::minstd_rand random(static_cast<unsigned>(group.items.size()));
    std::uniform_real_distribution<double> any(-1.0, 1.0);
    for (const Runtime::DrawItem& item : list_) {
        if (group.items.size() < 2 || views.size() >= PileShown) break;
        const Runtime::ResponderLink* link = item.responders.get();
        const auto among = [&](const Runtime::ResponderLink& l) {
            const auto& gesture = l.responder->gesture;
            return gesture && gesture->lift && gesture->owner == group.owner && std::ranges::contains(group.items, gesture->item);
        };
        while (link && !among(*link)) link = link->around.get();
        if (!link || !taken.insert(link->node).second) continue;
        const Rect& frame = link->frame;
        ViewPicture::View view{LeavesOf(list_, link->node, {frame.x, frame.y}), {frame.width, frame.height}};
        const double number = static_cast<double>(views.size());
        if (group.stacked) view.at = {number * StackStep, number * StackStep}, view.opacity = 1.0 - number * StackFades;
        else {
            view.at = {(lift.frame.width - frame.width) * 0.5 + any(random) * PileOff, (lift.frame.height - frame.height) * 0.5 + any(random) * PileOff};
            view.turn = any(random) * PileTurn, view.opacity = PileOpacity;
        }
        views.push_back(std::move(view));
    }
    const bool counted = group.items.size() > 1;
    if (counted) {
        ViewTree badge{Runtime::Element(DragCount{group.items.size()})};
        const Size size = badge.Layout({200.0, 18.0}, environment_);
        views.push_back({badge.Graph().Draw(), size, {-size.width * 0.5, -size.height * 0.5}});
    }
    return std::make_unique<ViewPicture>(fonts_, std::move(views), counted, switches_, appearance_);
}

// A view of the picture, in a layer of its own.
struct ViewPicture::Shown {
    View view;
    HostedLeaves leaves;
    GraphicIconLayers icons;
    Render::Layer layer;
};

//@own: the leaves of each view, moved to its corner
ViewPicture::ViewPicture(std::shared_ptr<ControlFonts> fonts, std::vector<View> views, bool counted, SwitchScene switches, Appearance appearance)
    : fonts_(std::move(fonts)), counted_(counted), switches_(std::move(switches)), appearance_(appearance) {
    for (View& view : views) {
        views_.push_back(std::make_unique<Shown>());
        views_.back()->view = std::move(view);
    }
}
//@own: the layers go with their owner
ViewPicture::~ViewPicture() = default;

//@own: every view with three times the shadow's radius around it
Rect ViewPicture::Extent() const {
    double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0;
    for (const std::unique_ptr<Shown>& shown : views_) {
        const View& v = shown->view;
        // A turned one reaches out by its half height's part of the turn, and its half width's.
        const double across = std::abs(std::sin(v.turn)) * v.size.height * 0.5, down = std::abs(std::sin(v.turn)) * v.size.width * 0.5;
        left = std::min(left, v.at.x - across), top = std::min(top, v.at.y - down);
        right = std::max(right, v.at.x + v.size.width + across), bottom = std::max(bottom, v.at.y + v.size.height + down);
    }
    const Runtime::ShadowEffect& shadow = counted_ ? GroupShadow : OneShadow;
    const double around = std::ceil(shadow.radius * 3.0 + shadow.y);
    return {std::floor(left - around), std::floor(top - around), std::ceil(right - left + 2.0 * around), std::ceil(bottom - top + 2.0 * around)};
}

//@own: the leaves at rest
void ViewPicture::Update(Render::Context& context, Render::LayerContext& layers, Point at, Size parent, double scale) {
    SetLayerFrame(root_, {0.0, 0.0, parent.width, parent.height});
    SetLayerFrame(group_, {0.0, 0.0, parent.width, parent.height});
    std::vector<Render::Layer*> group, all{&group_};
    for (std::size_t i = 0; i < views_.size(); ++i) {
        Shown& shown = *views_[i];
        const View& v = shown.view;
        const LeafFrame frame{context, layers, fonts_, {}, v.size, scale, std::nullopt, 0.0, switches_, [](const Runtime::DrawItem&) { return 0.0; }, appearance_};
        ArrangeSublayers(shown.layer, shown.leaves.Update(frame, v.items, [&](const Runtime::DrawItem& item) { return shown.icons.Show(context, fonts_->symbols, item, {}, scale); }));
        shown.leaves.Reclaim(), shown.icons.Reclaim();
        SetLayerFrame(shown.layer, {at.x + v.at.x, at.y + v.at.y, v.size.width, v.size.height});
        if (v.turn != 0.0) shown.layer.SetTransform({std::cos(v.turn), std::sin(v.turn), 0, 0, -std::sin(v.turn), std::cos(v.turn), 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        if (v.opacity != 1.0) shown.layer.SetOpacity(static_cast<float>(v.opacity));
        if (counted_ && i + 1 == views_.size()) all.push_back(&shown.layer);
        else group.insert(group.begin(), &shown.layer);
    }
    ArrangeSublayers(group_, group);
    SetDragShadow(group_, counted_ ? GroupShadow : OneShadow);
    group_.SetOpacity(counted_ ? static_cast<float>(GroupOpacity) : 1.0f);
    ArrangeSublayers(root_, all);
}

//@own: whether another frame is wanted
bool HostingView::NeedsFrame() const {
    return scrollsMove_ || tree_.Graph().NeedsUpdate() || tree_.Graph().Animating() || switches_.NeedsFrame() || replaces_.Running() || (leaves_ && leaves_->Moving());
}

} // namespace Glassier::Components
