#pragma once

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Runtime/Transition.h>
#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// SwiftUICore's GlassContainer rewritten over Glassier's own structs (M4 Stage 4, own call T2), headless: the items a container's
// content answers, their grouping into entries (Storage, the union), the resolver's matching, materializing and identity, the
// transition timing, and per frame the SDF elements, smoothness, glass and content effect GlassLayers takes.
//
// Readings (Glassier-Evidence): Notes\SwiftUICore\GlassUnion26B131.md, GlassMatching26B131.md, GlassTransitionTiming26B131.md,
// GlassMaterialize26B131.md, GlassBridge26B131.md, GlassAppearanceBlur26B131.md, Notes\DesignLibrary\GlassMaterialAnimation26B131.md,
// Notes\QuartzCore\SdfCulling26B131.md and Notes\Survey\GlassTransitionBoundary.md. No Swift ABI type: an item's PropertyList keys
// are fields here, an AnyHashable2 id is a string in a namespace (Runtime::GlassEffectIdentity), an AttributeGraph anchor is the
// item's rectangle.
//
// The update's flow is read (Glassier-Evidence Notes\SwiftUICore\GlassResolverFlow26B131.md): ResolvedStorageFilter.updateValue,
// Resolver.modelEntries (the stable ids, ResolvedIDs), animatedChangeUpdate, prepare, resolve (preProcess's diff by stable id
// through CollectionChanges.formChanges, then every removal, every insertion, every matched pair, then postProcess's sort),
// updateRemoval, updateInsertion, canReuseEntry, reuseEntry, containsItemsInEntry, resolvedMinOffset, adjustMatchedEntry's
// Appearance, preparingUpdate's advance from the stored phase, and GlassContainerResolvedTransaction's choice of the animation.
//
// What the container decides that SwiftUI's graph would decide, and is not read, is a seam, named in ContainerFrame::seams on every
// frame it is taken:
//   ItemChanges         updateMatched's item level (formChanges of a kept entry's items, updateItemInsertion, an item leaving an
//                       entry matched through sourceElement over items, the item states, the ≥ 2 items scale pulse, the tint
//                       mix of a kept pair) and preProcessEntry's copy of the items' properties are read as call lists only: a
//                       kept entry's items are replaced and the resolver's change flag is not raised by them.
//   MatchedFrame        how a reused entry's frame goes from its source's to its own: the entry keeps the source's stable id
//                       (migrateID) and its layout changes in the update's transaction; SwiftUI's frame animation of the entry
//                       view (GlassEntryLayout's placement) is not read: its four numbers follow the resolved animation from the
//                       frame as drawn to its own.
//   ScheduledHold       what a matched entry's ScheduledDelay holds until GlassEntryAnimationSupport's timer fires: Glassier
//                       holds its Appearance at the start adjustMatchedEntry writes, then advances it on the container's spring.
//   PhaseRest           when the cache's resolved phase goes back to rest after a change (the transaction's pending listener):
//                       when every number of the container has settled.
//   StableIDStart       the first value of Resolver +56, the counter modelEntries draws new stable ids from: 1.
//   ResolvedIDsCollect  when SeedValues.collect drops the ids an update did not refresh (updateValue's rest branch): at the first
//                       update after the container settled.
//   AnimatingUpdate     preparingUpdate's and animatingUpdate's entries for an update whose storage matches while animating: the
//                       drawn elements stay, the leaving ones included.
//   CurrentID           ResolvedIDs.currentID(entry:) (canReuseEntry's newSourceStableID) is read by name: the id the table gives
//                       the entry's ModelID, else its first item's implicit identity, without refreshing it.
//   SourceResultFlags   the source result's kind byte (+260) and flag (+360) that canReuseEntry, updateRemoval,
//                       updateInsertion and resolvedMinOffset test: 0 (an entry result, no flag).
//   StateMaterial       isMaterializing's test of the entry state's material (+0x300): taken as the entry's display material, so
//                       an entry materializing out sorts with the still ones.
//   ShapeBoundsSelection which items take part in an entry's bounds (GlassContainerCache.itemState's word +8): every item.
//   MaterialSettle      when a materializing entry's display material stops being "for animation" (postProcess,
//                       adjustTransitionState): when its springs settle.
//   HasCloseElement, CanOverride, PixelLengthSource, SpacingNil
//                       as GlassMatching26B131.md names them (the source when none is within the maximum distance: none; a tie
//                       at one distance: the first kept; the pixel length: the caller's; a nil smoothness: never (the
//                       container's is never nil)).
//   MergedDelay, MotionCancel, ChainedMatch, KickMirror  the pulse and the kick of a matched entry (GlassMatchedMotion.h).
//   MatchedTint         the tint's Color.MixProvider between two different tints of a morph is not carried.
//   InteractionContentEffect  MakeMaterial.contentEffect's per-entry interaction state: no entry is interacting (nil).
//   ContainerSmoothnessFunction  the container's own smoothness function byte (Effect +0x30): 0.
//   MaterializeGlass    the glass between the start and end glass at a frame ({start: 1 - p, end: p}, Stage 5's ResolveGlass):
//                       GlassShapesOf gives a container step the end glass; the progress is in the frame.
//   GlassID             _Glass.ID == (Entry.matches) is unread: the variant ids and whether both are tinted are compared.
//   ContainsItem        Entry.contains(item:) (canMaterializeEntry's removal test) is unread: an item of the same implicit
//                       identity and explicit id.
//   SettingsOverrideParts the transaction's SettingsOverride parts other than the transition settings (appearance, scale
//                       pulse, translation kick) are not carried (the Runtime's seam): the stock defaults are taken.
//   LeastNonzeroScaleFactor _ScaleEffect's replacement of a zero scale is unread; the container's scales are never 0.
// Accessibility branches (Reduce Motion, AccessibilityPrefersCrossFadeTransitions) are recorded, not taken (M4 D5). The bridge
// layers (EnableGlassEffectBridgeLayers off on a stock system, GlassBridge26B131.md) are not ported.
namespace Glassier::Components::GlassContainer {

// ---------------------------------------------------------------------------------------------------------------------------
// CoreGraphics' rectangle leaves, as the container's functions call them.

Rect RectNull();
bool RectIsNull(Rect r);
double RectGetMinX(Rect r);
double RectGetMaxX(Rect r);
double RectGetMinY(Rect r);
double RectGetMaxY(Rect r);
double RectGetWidth(Rect r);
double RectGetHeight(Rect r);
Rect RectUnion(Rect a, Rect b);
Rect RectIntersection(Rect a, Rect b);
bool RectEqualToRect(Rect a, Rect b);

// ---------------------------------------------------------------------------------------------------------------------------
// The glass an item carries, as the container compares it.

// _Glass.Smoothness: the function byte and the value.
struct Smoothness {
    std::uint8_t function = 0;
    double value = 0.0;
    bool operator==(const Smoothness&) const = default;
};

// _Glass.VariantOptions bits of the flags words (GlassIdentity26B131.md).
inline constexpr std::uint64_t kIdentityOption = 0x20000;
inline constexpr std::uint64_t kForceColorResolutionOption = 0x2000000;

// A _Glass: the recipe's configuration (its variant, appearance, tint, diffusion; its size and corner are the entry's frame and
// shape), the two flags words (+0x48 set, +0x50 cleared) and option 3, the glass's own smoothness.
struct Glass {
    Material::Recipe::GlassConfiguration configuration;
    std::uint64_t setOptions = 0;
    std::uint64_t clearedOptions = 0;
    std::optional<Smoothness> smoothness;
};

// _Glass.Variant.ID: the role and variant property list (here the variant) and the added and removed options.
struct VariantID {
    Material::Recipe::GlassVariant variant = Material::Recipe::GlassVariant::Regular;
    std::uint64_t setOptions = 0;
    std::uint64_t clearedOptions = 0;
    bool operator==(const VariantID&) const = default;
};

VariantID VariantIDOf(const Glass& glass);
// _Glass.identity(): flag 0x20000 set in +0x48 and cleared in +0x50.
Glass IdentityGlass(const Glass& glass);
// adjustMaterializedEntry's start glass G2: the identity glass with flag 0x2000000 set and cleared likewise.
Glass MaterializeStartGlass(const Glass& glass);

// The item's shape as its path's FixedRoundedRect answers: a corner radius (none: a capsule, half the shorter side) and curve.
struct ItemShape {
    std::optional<double> cornerRadius;
    std::uint32_t cornerCurve = 0;
    bool operator==(const ItemShape&) const = default;
};

// ---------------------------------------------------------------------------------------------------------------------------
// Items, entries, storage (GlassUnion26B131.md).

struct Item {
    std::uint64_t implicitID = 0;                               // +0, the view's identity
    std::optional<Runtime::GlassEffectIdentity> explicitID;     // +8, +16 glassEffectID
    bool isEnabled = true;                                      // +24
    Glass glass;                                                // +32..+72
    ItemShape shape;                                            // +72..+104 radii, +104 shape
    Rect frame{};                                               // ItemData +24: the settled bounds in the container's space
    std::uint32_t seed = 0;                                     // +112
    std::optional<Runtime::Animation> animation;                // +120
    bool hidden = false;                                        // HiddenKey
    std::optional<Runtime::GlassEffectIdentity> unionID;        // GroupIDKey and GroupNamespaceKey
    std::optional<Runtime::GlassEffectTransition> transition;   // TransitionKey (none: no key)
};

// Entry.ModelID: case group (variant id, isEnabled, union id and namespace) or case item (implicit, explicit id, namespace).
struct ModelID {
    enum class Case : std::uint8_t { Group, Item, Invalid };
    Case kind = Case::Invalid;
    VariantID variant{};
    bool isEnabled = false;
    Runtime::GlassEffectIdentity group;
    std::uint64_t implicitID = 0;
    std::optional<Runtime::GlassEffectIdentity> explicitID;
};

ModelID EntryIDOf(const Item& item);
bool ModelIDMatches(const ModelID& a, const ModelID& b);
// Entry.ModelID ==: group against group by GroupID == (variant id, isEnabled, union id and namespace), item against item by
// Item.ID == (implicit identity, explicit ids both nil or equal in one namespace), invalid only against invalid.
bool ModelIDEquals(const ModelID& a, const ModelID& b);

using StableID = std::uint64_t;

struct Entry {
    ModelID id;                     // +0
    Glass glass;                    // +56, the first item's
    ItemShape shape;                // +96, +128 the first item's
    std::vector<Item> items;        // +184
    bool isEnabled = true;          // +192
    bool isHidden = false;          // +193
    StableID stableID = 0;          // +248, Resolver.modelEntries' id
    std::uint32_t stateSeed = 0;    // +256
};

struct Storage {
    std::optional<double> smoothness;   // the configuration's (+0, +8)
    std::vector<Entry> entries;         // +24
};

bool AppendToExistingEntry(Storage& storage, const Item& item);
void AppendToNewEntry(Storage& storage, const Item& item);
// UpdatedContainerStorage.value: a union with a hidden member hides all its members, then each item joins the first entry that
// takes it or starts its own.
Storage UpdatedStorage(std::vector<Item> items, std::optional<double> smoothness);
bool EntryMatches(const Entry& a, const Entry& b);
bool StorageMatches(const Storage& a, const Storage& b);
// Entry.unionBounds: the union of the anchors' rectangles, null and NaN ones skipped.
Rect UnionBounds(std::span<const Rect> anchors);
// Entry.shapeBounds with options 0 over every item's frame (ShapeBoundsSelection); nullopt when the union is null.
std::optional<Rect> ShapeBounds(const Entry& entry);

// _GlassEffectTransition.MatchedGeometryConfiguration: word 0 a group id (2 or above: set), word 1 the maximum distance, which
// the byte at +16 says is nil when it is 1. Entry.matchedConfig of plain .matchedGeometry (or an item without a TransitionKey)
// is (0, 0, 1).
struct MatchedGeometryConfiguration {
    std::uint64_t groupID = 0;
    double maxDistance = 0.0;
    std::uint8_t tag = 1;
    std::optional<double> MaxDistance() const;
    bool operator==(const MatchedGeometryConfiguration&) const = default;
};

std::optional<MatchedGeometryConfiguration> MatchedConfig(const Entry& entry);
std::optional<Runtime::GlassEffectTransition> EntryTransition(const Entry& entry);

// ---------------------------------------------------------------------------------------------------------------------------
// Matching (GlassMatching26B131.md).

// The ResolverContext words the matcher reads.
struct ResolverContext {
    double defaultMaxDistance = 8.0;    // +64: the storage's smoothness value
    double pixelLength = 1.0;           // +72 (PixelLengthSource)
    Size containerSize{};               // the GeometryProxy's size
    bool allowMatchingGroups = false;   // +136, Transaction.allowGlassContainerMatchingGroups
};

// CGRect.subscript(Axis): the closed range along the axis (0 x, 1 y); (0, 0) for a null rectangle.
std::pair<double, double> RectAxisRange(Rect r, int axis);
// CGRect.minDistance(to:in:): 0 when the ranges overlap, else the least of the four edge distances.
double RectMinDistance(Rect self, Rect other, int axis);
double ResolvedDistance(Rect from, Rect to, double pixelLength);

struct GeometryResult {
    double distance = 0.0;      // +0
    bool flag = false;          // +8
    Rect a{}, b{};              // +16, +48: the candidate's and the target's bounds
    std::optional<Size> offset; // +80, +88, nil byte +96
};

// Entry.geometryResult(to:context:): `candidate` the source, `target` the entry it would morph into.
GeometryResult EntryGeometryResult(const Entry& candidate, const Entry& target, const ResolverContext& context);
bool SupportsMatching(const Entry& entry);
bool SupportsMatching(const Entry& target, const Entry& candidate, const ResolverContext& context);

struct SourceResult {
    std::size_t index = 0;          // the source's index among the candidates (+352)
    GeometryResult geometry;
};

// RandomAccessCollection.sourceElement(target:otherElements:config:context:) over the candidates (the old entries for an
// insertion, the new ones for a removal).
std::optional<SourceResult> SourceElement(const Entry& target, std::span<const Entry> candidates, const ResolverContext& context);
// Resolver.containsItemsInEntry(_:allowSelf:): an entry of `newEntries` (the resolver's +8, leaving ones included) has this
// entry's stable id (not counted with allowSelf) or contains one of its items.
bool ContainsItemsInEntry(const Entry& entry, bool allowSelf, std::span<const Entry> newEntries);
// canMatchEntry with containsItemsInEntry's answer given (`itemsInEntry`) and canReuseEntry's (`canReuse`).
bool CanMatchEntry(const Entry& entry, bool isRemoval, bool hasSource, bool canReuse, bool itemsInEntry);
bool CanMaterializeEntry(const Entry& entry, bool isRemoval, std::span<const Entry> newEntries);

// ---------------------------------------------------------------------------------------------------------------------------
// The diff of two updates (CollectionChanges, GlassResolverFlow26B131.md).

// CollectionChanges.Element: removed (a range of the old list), inserted (a range of the new list), matched (both).
struct CollectionChange {
    enum class Kind : std::uint8_t { Removed = 0, Inserted = 1, Matched = 2 };
    Kind kind = Kind::Matched;
    std::size_t fromBegin = 0, fromEnd = 0;   // old offsets (Removed, Matched)
    std::size_t toBegin = 0, toEnd = 0;       // new offsets (Inserted, Matched)
    bool operator==(const CollectionChange&) const = default;
};

// CollectionChanges.changedOffsets(from:to:limit:)'s walk over two lists of distinct stable ids: the removed old offsets and the
// inserted new offsets, ascending.
struct ChangedOffsets {
    std::vector<std::size_t> removed;
    std::vector<std::size_t> inserted;
};
ChangedOffsets ChangedOffsetsOf(std::span<const std::uint64_t> from, std::span<const std::uint64_t> to);
// convertOffsetsToRanges: runs of consecutive offsets as [begin, end) ranges.
std::vector<std::pair<std::size_t, std::size_t>> OffsetsToRanges(std::span<const std::size_t> offsets);
// CollectionChanges.formChanges(from:to:): the removals at a position first, then the insertions, then the matched run up to the
// next change.
std::vector<CollectionChange> FormChanges(std::span<const std::uint64_t> from, std::span<const std::uint64_t> to);
// Resolver.resolvedMinOffset(result:isRemoval:) over the update's changes: insertion, the offset unless the source lies in a
// removed range; removal, (0, 0) when the source lies in an inserted range, else nil.
std::optional<Size> ResolvedMinOffset(const SourceResult& result, bool isRemoval, std::span<const CollectionChange> changes);

// ResolvedIDs: the stable ids keyed by an entry's ModelID and by its items' implicit identities, each with the generation of the
// update that last wrote or found it (SeedValues).
struct ResolvedIDs {
    struct ModelKey {
        ModelID id;
        StableID stable = 0;
        std::uint32_t seed = 0;
    };
    struct ItemKey {
        std::uint64_t implicitID = 0;
        StableID stable = 0;
        std::uint32_t seed = 0;
    };
    std::vector<ModelKey> models;
    std::vector<ItemKey> items;

    // existingID(entry:): the entry's ModelID key, else its first item whose implicit key is present; the key found takes `seed`.
    std::optional<StableID> ExistingID(const Entry& entry, std::uint32_t seed);
    // The entry's id without refreshing it (seam CurrentID).
    std::optional<StableID> CurrentID(const Entry& entry) const;
    // The entry's ModelID key and each item's implicit key set to `stable` at `seed`.
    void Store(const Entry& entry, StableID stable, std::uint32_t seed);
    // SeedValues.collect: the keys not at `seed` are dropped.
    void Collect(std::uint32_t seed);
    // migrateID(from:to:): the source's existing id (its seed refreshed to `seed`) is removed under the source's ModelID key and
    // its items' keys and given to `entry`'s keys (updateID) at `seed`; the entry's stable id becomes the source's.
    void MigrateID(const Entry& source, Entry& entry, std::uint32_t seed);
};

// Resolver.modelEntries(storage:transaction:)'s ids: each entry takes its existing id unless an earlier entry of the update took
// it (the update's set, +48), else `next` (post-incremented) stored under its keys.
void AssignStableIDs(std::vector<Entry>& entries, ResolvedIDs& ids, StableID& next, std::uint32_t seed);

// ---------------------------------------------------------------------------------------------------------------------------
// The resolver (GlassResolverFlow26B131.md).

// What the resolver did with an entry of its output (+8 after resolve).
enum class Resolution : std::uint8_t {
    Kept,              // a matched pair of the diff (updateMatched)
    Reused,            // an insertion that reused its removed source (migrateID, updateMatched, reuseEntry)
    Inserted,          // an insertion that neither matched nor materialized: drawn at once
    MatchedIn,         // an insertion with adjustMatchedEntry
    MaterializeIn,     // an insertion with adjustMaterializedEntry
    MatchedOut,        // a removal kept with adjustMatchedEntry, appended
    MaterializeOut,    // a removal kept with adjustMaterializedEntry, appended
};

struct ResolvedEntry {
    Entry entry;
    Resolution resolution = Resolution::Kept;
    std::optional<SourceResult> source;   // MatchedIn, MatchedOut: the source result; Reused, Kept: the old entry's index
    std::optional<Size> minOffset;        // MatchedIn, MatchedOut: resolvedMinOffset
};

struct ResolverOutput {
    std::vector<ResolvedEntry> entries;   // the new entries, the kept removals appended, in postProcess's order
    bool changed = false;                 // Resolver +24
    bool materialized = false;            // Resolver +25: an entry materialized (the update is ResolvedUpdate 1)
    std::vector<CollectionChange> changes;
};

// prepare(oldEntries:newEntries:context:) and resolve(): nothing when both lists are empty; else preProcess (the diff by stable
// id), every removal (updateRemoval), every insertion (updateInsertion), every matched pair (updateMatched), then postProcess (the
// sort: entries not materializing first, then by stable id). `ids` answers canReuseEntry's currentID and takes migrateID's moves
// at the update's seed `seed`.
ResolverOutput Resolve(std::span<const Entry> oldEntries, std::vector<Entry> newEntries, const ResolverContext& context,
                       ResolvedIDs& ids, std::uint32_t seed = 0);

// ---------------------------------------------------------------------------------------------------------------------------
// Settings and timing (GlassTransitionTiming26B131.md, GlassMatching26B131.md, GlassMaterialize26B131.md).

// GlassContainer.AppearanceSettings: the scale's maximum and the two deltas, and the blur radius.
struct AppearanceSettings {
    double scaleMaximum = 1.2;
    double deltaX = 16.0;
    double deltaY = 16.0;
    double blurRadius = 10.0;
    bool operator==(const AppearanceSettings&) const = default;
};

AppearanceSettings MaterializeAppearanceSettings();
AppearanceSettings MatchedAppearanceSettings();

// GlassContainer.Appearance (72 bytes): the scale factor, a pending Double? (+8, nil byte +0x10), opacity, blur radius, settings.
struct Appearance {
    double factor = 0.0;
    std::optional<double> pending;
    double opacity = 1.0;
    double blurRadius = 0.0;
    AppearanceSettings settings;
    bool operator==(const Appearance&) const = default;
};

Appearance AppearanceInit();
void AdvanceAppearance(Appearance& appearance, Runtime::TransitionPhase from, const std::optional<Runtime::GlassEffectTransition>& transition);

// GlassAppearanceScaleEffect.effectValue(size:): the ProjectionTransform's nine words (a, b, w0, c, d, w1, tx, ty, w2).
std::array<double, 9> AppearanceScaleEffect(double factor, const AppearanceSettings& settings, Size size);
// The entry's frame under that effect about its centre (AppearanceGeometry): the transform applied to (0, 0, size), placed at the
// frame's origin.
Rect AppearanceFrame(Rect frame, double factor, const AppearanceSettings& settings);

// Effect.resolvedSmoothness: option 3 of the glass when present, else the effect's own.
Smoothness ResolvedSmoothness(const std::optional<Smoothness>& glassOption, Smoothness effect);

// The container's transition animation for a transaction: Animation.default becomes TransitionSettings.resolvedTransitionAnimation
// (Spring(duration: 0.5, bounce: 0.3) by default, the critically damped variant for update 1), any other passes through.
Runtime::Animation ResolvedTransitionAnimation(const Runtime::GlassContainerTransitionSettings& settings, bool criticallyDamped);
Runtime::Animation ContainerAnimation(const Runtime::Transaction& transaction);

// The cache's resolved phase as GlassContainerResolvedTransaction reads it after a change: at rest, or animating with the update's
// payload (ResolvedUpdate 1 when an entry materialized, else the entries' fallback animation when the transaction had none).
struct ResolvedPhase {
    bool animating = false;
    bool materialized = false;
    std::optional<Runtime::Animation> fallback;
};
// GlassContainerResolvedTransaction.updateValue: at rest the transaction passes unchanged; animating, update 1 replaces
// Animation.default by the critically damped transition spring, else a transaction without animation (and not disabled) takes
// the fallback, and Animation.default becomes the transition spring.
Runtime::Animation ResolvedTransactionAnimation(const Runtime::Transaction& transaction, const ResolvedPhase& phase);
// glassEntryShapeAnimation: with no animation and animations not disabled, the first item with an animation gives its own.
Runtime::Animation EntryShapeAnimation(const Entry& entry, const Runtime::Transaction& transaction);

// ScalePulseSettings and the TranslationKick settings adjustMatchedEntry fills, in the order the asm stores them.
struct ScalePulseSettings {
    std::array<Runtime::SpringValue, 4> springs;
    std::array<double, 7> constants;   // 1.2, 1.2, 16, 16, 0.135, 0.17, 10
};
struct TranslationKickSettings {
    std::array<Runtime::SpringValue, 2> springs;
    std::array<double, 3> constants;   // 0.06, 0.18, 6.0
};

ScalePulseSettings DefaultScalePulseSettings();
TranslationKickSettings DefaultTranslationKickSettings();
// TranslationKick.kickDistance: the mean of the vectors divided by `divisor` (self +0x68).
Size KickDistance(std::span<const Size> vectors, double divisor);

// ---------------------------------------------------------------------------------------------------------------------------
// The container over time.

enum class ContentEffect : std::uint8_t { None = 0, Clip = 1, Lense = 2 };

// One SDF element of a frame: one entry.
struct FrameElement {
    StableID stableID = 0;
    ModelID id;
    std::vector<std::uint64_t> items;   // the implicit identities of the entry's items
    Rect frame{};                       // container points, the appearance scale, the pulse and the kick applied
    ItemShape shape;
    Glass glass;                        // the end glass (G)
    std::optional<Glass> startGlass;    // the start glass while materializing (G2 inserting, G leaving)
    double materializeProgress = 1.0;   // the end glass's weight: {start: 1 - p, end: p}
    // The entry's Appearance as GlassAppearanceStateModifier draws it on the items' content: opacity, blur radius and the scale
    // effect (its factor and the transform of the entry's size).
    double contentOpacity = 1.0;
    double contentBlurRadius = 0.0;
    double scaleFactor = 0.0;
    std::array<double, 9> contentScale{1, 0, 0, 0, 1, 0, 0, 0, 1};
    Size contentShift{};                // how far a pulse and a kick have taken the entry's centre
    enum class Transition : std::uint8_t { None, Matched, MaterializeIn, MaterializeOut };
    Transition transition = Transition::None;
    bool leaving = false;
    std::optional<double> startDelay;                       // a matched entry's, seconds
    std::optional<ScalePulseSettings> scalePulse;           // a matched entry's under the default animation
    std::optional<TranslationKickSettings> translationKick; // a matched insertion's under the default animation
};

struct ContainerFrame {
    Smoothness smoothness;
    std::optional<ContentEffect> contentEffect;   // MakeMaterial.contentEffect: .clip while any element materializes
    std::vector<FrameElement> elements;           // in the storage's order, the leaving ones after
    std::vector<std::string> seams;
};

struct ContainerSettings {
    std::optional<double> spacing;      // GlassEffectContainer(spacing:)
    Size size{};                        // the container's size (points)
    double pixelLength = 1.0;
    Point origin{};                     // where the container is in the space of its items' frames
};

// Runs an action at host time + delay inside a transaction with Animation.default (Runtime::Graph::Schedule).
using Scheduler = std::function<std::uint64_t(double delay, std::function<void()> action)>;

class Container {
public:
    explicit Container(ContainerSettings settings, Scheduler scheduler = {});
    ~Container();
    Container(const Container&) = delete;
    Container& operator=(const Container&) = delete;

    // The content answered `items` in `transaction`: the storage is rebuilt, diffed against the last one and resolved.
    void Update(std::vector<Item> items, const Runtime::Transaction& transaction);
    // The room of its content, which a matched glass waits by (points).
    void SetRoom(const Rect& room);
    // The animation clock (host seconds).
    void Advance(double seconds);
    ContainerFrame Frame() const;
    bool Animating() const;
    const Storage& Current() const;

    struct Impl;

private:
    std::shared_ptr<Impl> impl_;
};

// The frame's elements as GlassLayers takes them: each element's glass at its frame (body pixels at `scale`,
// the container's top-left at `origin` in body points), the container's metrics over all of them.
std::vector<GlassShape> GlassShapesOf(const ContainerFrame& frame, Point origin, double scale);

} // namespace Glassier::Components::GlassContainer
