#include <Glassier/Components/GlassContainer.h>

#include <Glassier/Material/SdfElementGroup.h>

#include "GlassMatchedMotion.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

// The container over time, in the flow read in Glassier-Evidence Notes\SwiftUICore\GlassResolverFlow26B131.md: each update's
// storage gets its stable ids (modelEntries); a changed storage is resolved against the last update's model entries
// (animatedChangeUpdate, prepare, resolve); every animated number is on a Runtime spring driven by the animation
// GlassContainerResolvedTransaction gives the update; and the frame the host composes. See GlassContainer.h for the seams.
namespace Glassier::Components::GlassContainer {

namespace {

// A target that stays the same lets the spring go on.
//@own: a spring moved to `target` with `animation`, or put there at once when it has none (as the Runtime moves its frames)
void Move(Runtime::Spring& spring, double target, const Runtime::Animation& animation) {
    if (!animation.Animates()) {
        if (target != spring.Target()) spring.Jump(target);
        return;
    }
    spring.SetParameters(animation.Parameters());
    spring.SetTarget(target);
}

//@own: a spring at rest on `value`; its parameters are replaced by the first animation that moves it
Runtime::Spring At(double value) {
    return Runtime::Spring(Runtime::Animation::Default().Parameters(), value);
}

//@own: the seams every frame of the container takes (GlassContainer.h)
std::vector<std::string> FrameSeams() {
    return {"ItemChanges",          "MatchedFrame",       "ScheduledHold",           "PhaseRest",
            "StableIDStart",        "ResolvedIDsCollect", "AnimatingUpdate",         "CurrentID",
            "SourceResultFlags",    "StateMaterial",      "ShapeBoundsSelection",    "MaterialSettle",
            "HasCloseElement",      "CanOverride",        "ContainsItem",            "PixelLengthSource",
            "MatchedTint",          "InteractionContentEffect",
            "ContainerSmoothnessFunction", "GlassID",     "MaterializeGlass",        "SettingsOverrideParts"};
}

} // namespace

struct Container::Impl {
    // One drawn entry: its entry, its four frame numbers, its Appearance's three and the material's progress, each on a spring.
    struct Element {
        Entry entry;
        FrameElement::Transition transition = FrameElement::Transition::None;
        bool leaving = false;
        std::array<Runtime::Spring, 4> frame{At(0), At(0), At(0), At(0)};
        Runtime::Spring factor = At(0.0);
        Runtime::Spring opacity = At(1.0);
        Runtime::Spring blur = At(0.0);
        Runtime::Spring progress = At(1.0);
        AppearanceSettings settings = MaterializeAppearanceSettings();
        Glass endGlass;
        std::optional<Glass> startGlass;
        std::optional<double> startDelay;
        std::optional<std::uint64_t> scheduled;
        Appearance held;   // the Appearance a scheduled start advances to (ScheduledHold)
        std::optional<ScalePulseSettings> scalePulse;
        std::optional<TranslationKickSettings> translationKick;
        // Views of their own, which a change of the entry's state leaves running.
        ScalePulse pulse;
        TranslationKick kick;

        //@own: whether every spring of the element is at rest
        bool Settled() const {
            for (const Runtime::Spring& s : frame)
                if (!s.Settled()) return false;
            return factor.Settled() && opacity.Settled() && blur.Settled() && progress.Settled() && !scheduled;
        }

        //@own: the element's frame springs moved to `r`
        void MoveFrame(Rect r, const Runtime::Animation& animation) {
            Move(frame[0], r.x, animation);
            Move(frame[1], r.y, animation);
            Move(frame[2], r.width, animation);
            Move(frame[3], r.height, animation);
        }

        //@own: the element's frame springs put on `r` at once
        void JumpFrame(Rect r) {
            frame[0].Jump(r.x);
            frame[1].Jump(r.y);
            frame[2].Jump(r.width);
            frame[3].Jump(r.height);
        }

        //@own: the Appearance's three numbers put on `a` at once
        void JumpAppearance(const Appearance& a) {
            factor.Jump(a.factor);
            opacity.Jump(a.opacity);
            blur.Jump(a.blurRadius);
        }

        //@own: the Appearance's three numbers moved to `a` with `animation`
        void MoveAppearance(const Appearance& a, const Runtime::Animation& animation) {
            Move(factor, a.factor, animation);
            Move(opacity, a.opacity, animation);
            Move(blur, a.blurRadius, animation);
        }

        //@own: resetAnimatedState removed the entry's state: the Appearance and the material at rest, no transition
        void Reset() {
            JumpAppearance(AppearanceInit());
            progress.Jump(1.0);
            settings = MaterializeAppearanceSettings();
            startGlass.reset();
            startDelay.reset();
            scheduled.reset();
            scalePulse.reset();
            translationKick.reset();
            transition = FrameElement::Transition::None;
            leaving = false;
        }

        //@own: the frame as the springs hold it
        Rect Current() const { return {frame[0].Value(), frame[1].Value(), frame[2].Value(), frame[3].Value()}; }
    };

    ContainerSettings settings;
    Scheduler scheduler;
    bool built = false;
    Storage storage;
    std::vector<Entry> model;          // ResolvedStorageFilter +128: the last update's model entries
    ResolvedIDs ids;                   // Resolver +32
    StableID nextStable = 1;           // Resolver +56 (StableIDStart)
    std::uint32_t seed = 0;            // Resolver +40
    ResolvedPhase phase;               // GlassContainerCache +152, +160
    std::vector<Element> elements;     // the drawn entries in the resolver's order

    //@own: the container's storage smoothness: GlassEffectContainer(spacing:)'s, as SdfElementGroup reads it
    double SmoothnessValue() const { return Material::SdfEffect::GlassEffectContainerSmoothness(settings.spacing); }

    //@own: the element holding `stable`, else nullptr
    Element* Find(StableID stable) {
        for (Element& e : elements)
            if (e.entry.stableID == stable) return &e;
        return nullptr;
    }

    //@own: whether any element still moves or waits
    bool Moving() const {
        for (const Element& e : elements)
            if (!e.Settled()) return true;
        return false;
    }

    // What a matched entry's source does with it, or the entry itself: gathered over the update, its kicks as one.
    struct Movement {
        std::optional<Point> anchor;
        bool blurs = false;
        std::vector<Size> kicks;
    };

    // The entry that comes pulses, and with a start delay is kicked; its source pulses and is kicked at once. The source of one that leaves pulses.
    //@re D SwiftUICore Resolver.adjustMatchedEntry(_:sourceResult:isRemoval:)
    std::map<StableID, Movement> Movements(const std::vector<ResolvedEntry>& entries, const std::vector<Entry>& now) const {
        std::map<StableID, Movement> movements;
        for (const Resolution way : {Resolution::MatchedOut, Resolution::MatchedIn})
            for (const ResolvedEntry& r : entries) {
                if (r.resolution != way || !r.source) continue;
                const GeometryResult& geometry = r.source->geometry;
                const Point anchor = TransitionAnchor(geometry, {settings.origin.x, settings.origin.y, settings.size.width, settings.size.height});
                const bool blurs = LikeAreas(geometry), comes = way == Resolution::MatchedIn;
                const auto move = [&](StableID stable, bool kicked) {
                    Movement& movement = movements[stable];
                    movement.anchor = anchor, movement.blurs = blurs;
                    if (kicked && geometry.offset) movement.kicks.push_back(*geometry.offset);
                };
                if (comes) move(r.entry.stableID, r.minOffset.has_value());
                move((comes ? model : now)[r.source->index].stableID, comes);
            }
        return movements;
    }

    //@own: the pulses and the kicks begun
    void Begin(const std::map<StableID, Movement>& movements) {
        for (const auto& [stable, movement] : movements) {
            Element* e = Find(stable);
            if (!e) continue;
            if (movement.anchor) e->pulse.Start(DefaultScalePulseSettings(), *movement.anchor, movement.blurs);
            const TranslationKickSettings kick = DefaultTranslationKickSettings();
            if (!movement.kicks.empty()) e->kick.Start(kick, KickDistance(movement.kicks, kick.constants[2]));
        }
    }

    // A leaving element whose springs settled is dropped (RemovalCompletion, as the Runtime's); a settled transition ends: the
    // material stops being for animation (MaterialSettle).
    //@own: the elements whose transition ended
    void Settle() {
        std::vector<Element> kept;
        for (Element& e : elements) {
            if (e.leaving && e.Settled()) continue;
            if (!e.leaving && e.Settled() && e.transition != FrameElement::Transition::None) {
                e.transition = FrameElement::Transition::None;
                e.startGlass.reset();
                e.startDelay.reset();
                e.scalePulse.reset();
                e.translationKick.reset();
            }
            kept.push_back(std::move(e));
        }
        elements = std::move(kept);
    }
};

//@own: the container's state, shared with the scheduled starts it hands the Graph
Container::Container(ContainerSettings settings, Scheduler scheduler) : impl_(std::make_shared<Impl>()) {
    impl_->settings = settings;
    impl_->scheduler = std::move(scheduler);
}

//@own: the scheduled starts hold the state weakly and find it gone
Container::~Container() = default;

// ResolvedStorageFilter.updateValue: the storage, the model entries and their stable ids (modelEntries, with the entries'
// fallback animation: the first item's when the transaction has none and animations are not disabled). A storage that does not
// match the last one (or the first) takes animatedChangeUpdate: resetAnimatedState of the new model entries, prepare with the last
// model entries, resolve; a change marks the phase animating with ResolvedUpdate 1 after a materialize, else the fallback when the
// transaction has no animation, and the resolver's entries are drawn; no change draws the model entries. A matching storage keeps
// the drawn entries (seam AnimatingUpdate). Each number then moves with the animation GlassContainerResolvedTransaction gives:
// adjustMaterializedEntry's and adjustMatchedEntry's starts at once (the first pass is unanimated), preparingUpdate's advance from
// the stored phase with the animation.
//@re D SwiftUICore ResolvedStorageFilter.updateValue()
void Container::Update(std::vector<Item> items, const Runtime::Transaction& transaction) {
    Impl& impl = *impl_;
    // PhaseRest and ResolvedIDsCollect: an update that finds the container settled finds the phase at rest.
    if (impl.built && !impl.Moving()) {
        impl.phase = {};
        impl.ids.Collect(impl.seed);
    }
    Storage next = UpdatedStorage(std::move(items), impl.SmoothnessValue());
    std::vector<Entry> model = next.entries;
    ++impl.seed;
    AssignStableIDs(model, impl.ids, impl.nextStable, impl.seed);
    std::optional<Runtime::Animation> fallback;
    if (!transaction.disablesAnimations && !transaction.animation.Animates())
        for (const Entry& e : model) {
            for (const Item& item : e.items)
                if (item.animation) {
                    fallback = item.animation;
                    break;
                }
            if (fallback) break;
        }

    ResolverContext context;
    context.defaultMaxDistance = impl.SmoothnessValue();
    context.pixelLength = impl.settings.pixelLength;
    context.containerSize = impl.settings.size;
    context.allowMatchingGroups = transaction.allowGlassContainerMatchingGroups;
    const bool defaultAnimation = transaction.AnimationIsDefault() || transaction.useDefaultGlassContainerAnimation;

    if (impl.built && StorageMatches(impl.storage, next)) {
        const Runtime::Animation animation = ResolvedTransactionAnimation(transaction, impl.phase);
        Runtime::Transaction resolved = transaction;
        resolved.animation = animation;
        for (const Entry& entry : model) {
            Impl::Element* drawn = impl.Find(entry.stableID);
            if (!drawn) continue;
            const std::optional<Rect> bounds = ShapeBounds(entry);
            drawn->entry = entry;
            if (drawn->transition != FrameElement::Transition::MaterializeOut) drawn->endGlass = entry.glass;
            drawn->MoveFrame(bounds ? *bounds : Rect{}, EntryShapeAnimation(entry, resolved));
        }
        impl.storage = std::move(next);
        impl.model = std::move(model);
        impl.Settle();
        return;
    }

    ResolverOutput out = Resolve(impl.model, model, context, impl.ids, impl.seed);
    if (out.changed) {
        impl.phase = {true, out.materialized, transaction.animation.Animates() ? std::nullopt : fallback};
        // GraphHost.continueTransaction re-runs the update in the same transaction: modelEntries again (its seed incremented)
        // finds the ids migrateID moved, so the model entries kept for the next update carry them.
        ++impl.seed;
        AssignStableIDs(model, impl.ids, impl.nextStable, impl.seed);
    }
    const Runtime::Animation animation = ResolvedTransactionAnimation(transaction, impl.phase);
    impl.phase.fallback.reset();   // the payload only enters on the phase's change
    Runtime::Transaction resolved = transaction;
    resolved.animation = animation;

    const std::map<StableID, Impl::Movement> movements = defaultAnimation ? impl.Movements(out.entries, model) : std::map<StableID, Impl::Movement>{};

    // The drawn order: the resolver's entries after a change, else the model entries (with the resolver's answer for each).
    std::vector<ResolvedEntry> order;
    if (out.changed) {
        order = std::move(out.entries);
    } else {
        for (const Entry& entry : model)
            for (const ResolvedEntry& r : out.entries)
                if (r.entry.stableID == entry.stableID && r.resolution != Resolution::MatchedOut &&
                    r.resolution != Resolution::MaterializeOut)
                    order.push_back(r);
    }

    std::vector<Impl::Element> fresh;
    for (ResolvedEntry& r : order) {
        const Entry& entry = r.entry;
        const std::optional<Rect> bounds = ShapeBounds(entry);
        const Rect target = bounds ? *bounds : Rect{};
        Impl::Element* drawn = impl.Find(entry.stableID);
        const std::optional<Runtime::GlassEffectTransition> t = EntryTransition(entry);
        const bool disabled = t && t->tag <= 0x3F && (t->word0 & 0xFF) == 1;
        switch (r.resolution) {
        case Resolution::Kept:
        case Resolution::Reused: {
            // updateMatched (or migrateID and reuseEntry): the drawn element continues; resetAnimatedState removed its state.
            Impl::Element e = drawn ? *drawn : Impl::Element{};
            if (!drawn) e.JumpFrame(target);
            e.Reset();
            e.entry = entry;
            e.endGlass = entry.glass;
            e.MoveFrame(target, EntryShapeAnimation(entry, resolved));
            fresh.push_back(std::move(e));
            break;
        }
        case Resolution::Inserted: {
            Impl::Element e;
            e.entry = entry;
            e.endGlass = entry.glass;
            e.JumpFrame(target);
            fresh.push_back(std::move(e));
            break;
        }
        case Resolution::MaterializeIn: {
            // adjustMaterializedEntry, an insertion: the Appearance (pending nil: factor 1, opacity 0, blur the radius) unless the
            // transition is .materialize(contentEffect: .disabled); phase willAppear; the glass from G2 to G.
            Impl::Element e;
            e.entry = entry;
            e.endGlass = entry.glass;
            e.JumpFrame(target);
            e.transition = FrameElement::Transition::MaterializeIn;
            e.settings = MaterializeAppearanceSettings();
            Appearance start = AppearanceInit();
            if (!disabled) {
                start.factor = start.pending ? *start.pending : 1.0;
                start.pending.reset();
                start.opacity = 0.0;
                start.blurRadius = e.settings.blurRadius;
                start.settings = e.settings;
            }
            Appearance end = start;
            AdvanceAppearance(end, Runtime::TransitionPhase::WillAppear, t);
            e.JumpAppearance(start);
            e.MoveAppearance(end, animation);
            e.startGlass = MaterializeStartGlass(entry.glass);
            e.progress.Jump(0.0);
            Move(e.progress, 1.0, animation);
            fresh.push_back(std::move(e));
            break;
        }
        case Resolution::MaterializeOut: {
            // adjustMaterializedEntry, a removal: (pending nil: factor 0, opacity 1, blur 0), phase didDisappear; G to G2.
            Impl::Element e = drawn ? *drawn : Impl::Element{};
            if (!drawn) e.JumpFrame(target);
            e.entry = entry;
            e.leaving = true;
            e.transition = FrameElement::Transition::MaterializeOut;
            e.scheduled.reset();
            e.startDelay.reset();
            e.settings = MaterializeAppearanceSettings();
            Appearance start = AppearanceInit();
            start.settings = e.settings;
            if (!disabled) {
                start.factor = start.pending ? *start.pending : 0.0;
                start.pending.reset();
                start.opacity = 1.0;
                start.blurRadius = 0.0;
            }
            Appearance end = start;
            AdvanceAppearance(end, Runtime::TransitionPhase::DidDisappear, t);
            e.JumpAppearance(start);
            e.MoveAppearance(end, animation);
            e.startGlass = entry.glass;
            e.endGlass = MaterializeStartGlass(entry.glass);
            e.progress.Jump(0.0);
            Move(e.progress, 1.0, animation);
            fresh.push_back(std::move(e));
            break;
        }
        case Resolution::MatchedIn:
        case Resolution::MatchedOut: {
            // adjustMatchedEntry: the settings (0.2, 16, 16, 10); an insertion starts at (pending nil: 1, opacity 0, blur 10),
            // phase willAppear; a removal at (pending nil: 0, opacity 1, blur 0), phase didDisappear; skipped for
            // .materialize(contentEffect: .disabled). preparingUpdate advances from the phase. Under Animation.default (or
            // useDefaultGlassContainerAnimation): the scale pulse, the kick for an insertion, and with a minimum offset the
            // start delay, which holds the Appearance (ScheduledHold).
            const bool removal = r.resolution == Resolution::MatchedOut;
            Impl::Element e = removal && drawn ? *drawn : Impl::Element{};
            if (!removal || !drawn) e.JumpFrame(target);
            e.entry = entry;
            e.endGlass = entry.glass;
            e.startGlass.reset();
            e.progress.Jump(1.0);
            e.leaving = removal;
            e.transition = FrameElement::Transition::Matched;
            e.settings = MatchedAppearanceSettings();
            Appearance start = AppearanceInit();
            start.settings = e.settings;
            if (!disabled) {
                start.factor = start.pending ? *start.pending : (removal ? 0.0 : 1.0);
                start.pending.reset();
                start.opacity = removal ? 1.0 : 0.0;
                start.blurRadius = removal ? 0.0 : e.settings.blurRadius;
            }
            Appearance end = start;
            AdvanceAppearance(end, removal ? Runtime::TransitionPhase::DidDisappear : Runtime::TransitionPhase::WillAppear, t);
            e.JumpAppearance(start);
            e.startDelay.reset();
            e.scheduled.reset();
            e.scalePulse.reset();
            e.translationKick.reset();
            if (defaultAnimation && !removal) e.scalePulse = DefaultScalePulseSettings(), e.translationKick = DefaultTranslationKickSettings();
            if (r.minOffset && defaultAnimation && impl.scheduler) {
                const double delay = Runtime::GlassMatchedEntryStartDelay({r.minOffset->width, r.minOffset->height},
                                                                          impl.settings.size,
                                                                          Runtime::GlassContainerTransitionSettings::Default());
                e.startDelay = delay;
                e.held = end;
                std::weak_ptr<Impl> weak = impl_;
                const StableID stable = entry.stableID;
                e.scheduled = impl.scheduler(delay, [weak, stable] {
                    const std::shared_ptr<Impl> live = weak.lock();
                    if (!live) return;
                    Impl::Element* held = live->Find(stable);
                    if (!held || !held->scheduled) return;
                    held->scheduled.reset();
                    const Runtime::Transaction* now = Runtime::Detail::CurrentTransaction();
                    Runtime::Transaction fired;
                    fired.animation = Runtime::Animation::Default();
                    held->MoveAppearance(held->held, ContainerAnimation(now ? *now : fired));
                });
            } else {
                e.MoveAppearance(end, animation);
            }
            fresh.push_back(std::move(e));
            break;
        }
        }
    }
    impl.elements = std::move(fresh);
    impl.Begin(movements);
    impl.storage = std::move(next);
    impl.model = std::move(model);
    impl.built = true;
    impl.Settle();
}

//@own: see the header
void Container::SetRoom(const Rect& room) { impl_->settings.origin = {room.x, room.y}, impl_->settings.size = {room.width, room.height}; }

// Each spring advances; then the settled transitions end and the settled leaving elements go.
//@own: the container's clock
void Container::Advance(double seconds) {
    Impl& impl = *impl_;
    for (Impl::Element& e : impl.elements) {
        for (Runtime::Spring& s : e.frame) s.Advance(seconds);
        e.factor.Advance(seconds);
        e.opacity.Advance(seconds);
        e.blur.Advance(seconds);
        e.progress.Advance(seconds);
        e.pulse.Advance(seconds), e.kick.Advance(seconds);
    }
    impl.Settle();
}

// Per element: the frame under the Appearance's scale with the element's settings (AppearanceGeometry; a matched entry's maximum
// is 0.2), the glass and its progress, the content's opacity, blur and scale; a hidden entry gives no path. The smoothness is
// resolvedSmoothness of the first element's glass over the container's own; the content effect is .clip while any element's
// material is for animation (MakeMaterial.contentEffect).
//@own: the frame the host composes, from the read functions
ContainerFrame Container::Frame() const {
    const Impl& impl = *impl_;
    ContainerFrame frame;
    frame.seams = FrameSeams();
    const Smoothness own{0, impl.SmoothnessValue()};
    frame.smoothness = impl.elements.empty() ? own : ResolvedSmoothness(impl.elements.front().entry.glass.smoothness, own);
    bool forAnimation = false;
    for (const Impl::Element& e : impl.elements) {
        if (e.entry.isHidden) continue;
        FrameElement out;
        out.stableID = e.entry.stableID;
        out.id = e.entry.id;
        for (const Item& item : e.entry.items) out.items.push_back(item.implicitID);
        out.shape = e.entry.shape;
        out.glass = e.endGlass;
        out.startGlass = e.startGlass;
        out.materializeProgress = e.startGlass ? e.progress.Value() : 1.0;
        out.scaleFactor = e.factor.Value();
        out.contentOpacity = e.opacity.Value();
        out.contentBlurRadius = e.blur.Value();
        const Rect base = e.Current();
        out.frame = AppearanceFrame(base, out.scaleFactor, e.settings);
        out.contentScale = AppearanceScaleEffect(out.scaleFactor, e.settings, {base.width, base.height});
        // Then the pulse about its anchor of the entry's own size, and the kick outside it.
        if (!e.pulse.Settled() || !e.kick.Settled()) {
            const Size pulse = e.pulse.Scale({base.width, base.height}), kick = e.kick.Offset();
            const Point about{base.x + e.pulse.Anchor().x * base.width, base.y + e.pulse.Anchor().y * base.height};
            out.contentShift = {(pulse.width - 1.0) * (base.x + base.width * 0.5 - about.x) + kick.width, (pulse.height - 1.0) * (base.y + base.height * 0.5 - about.y) + kick.height};
            out.frame = {about.x + pulse.width * (out.frame.x - about.x) + kick.width, about.y + pulse.height * (out.frame.y - about.y) + kick.height, out.frame.width * pulse.width,
                         out.frame.height * pulse.height};
            out.contentScale[0] *= pulse.width, out.contentScale[4] *= pulse.height;
            out.contentBlurRadius = std::hypot(std::max(out.contentBlurRadius, 0.0), std::max(e.pulse.BlurRadius(), 0.0));
        }
        out.transition = e.transition;
        out.leaving = e.leaving;
        out.startDelay = e.startDelay;
        out.scalePulse = e.scalePulse;
        out.translationKick = e.translationKick;
        if (e.startGlass) forAnimation = true;
        frame.elements.push_back(std::move(out));
    }
    if (forAnimation) frame.contentEffect = ContentEffect::Clip;
    return frame;
}

//@own: whether any number still moves or a start waits
bool Container::Animating() const {
    return impl_->Moving() || std::ranges::any_of(impl_->elements, [](const Impl::Element& e) { return !e.pulse.Settled() || !e.kick.Settled(); });
}

//@own: the last update's storage
const Storage& Container::Current() const {
    return impl_->storage;
}

// Each element's glass configuration at its frame (Width, Height; CornerRadius from the shape: none for a capsule), placed in the
// body, the container's ShapeMetrics over all of them (as GlassButtonSceneOf groups a container's glasses).
//@own: the bridge from the container's frame to GlassLayers (seam MaterializeGlass: the end glass is drawn)
std::vector<GlassShape> GlassShapesOf(const ContainerFrame& frame, Point origin, double scale) {
    std::vector<GlassShape> shapes;
    std::vector<Material::Recipe::GlassShapeSize> sizes;
    for (const FrameElement& e : frame.elements) {
        GlassShape shape;
        shape.configuration = e.glass.configuration;
        shape.configuration.Width = e.frame.width;
        shape.configuration.Height = e.frame.height;
        shape.configuration.CornerRadius = e.shape.cornerRadius;
        shape.configuration.CornerCurve = e.shape.cornerCurve;
        shape.x = (origin.x + e.frame.x) * scale;
        shape.y = (origin.y + e.frame.y) * scale;
        shape.scale = scale;
        sizes.push_back({e.frame.width, e.frame.height});
        shapes.push_back(std::move(shape));
    }
    const std::optional<Material::Recipe::GlassShapeMetrics> metrics = Material::Recipe::GlassShapeMetricsOf(sizes);
    for (GlassShape& shape : shapes) shape.configuration.Metrics = metrics;
    return shapes;
}

} // namespace Glassier::Components::GlassContainer
