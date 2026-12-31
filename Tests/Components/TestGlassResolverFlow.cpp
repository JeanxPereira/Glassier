// The glass container's update flow (M4 Stage 4, seam ResolverFlow closed), headless: the diff of two updates by stable id
// (CollectionChanges.changedOffsets, convertOffsetsToRanges, formChanges), the stable ids (ResolvedIDs, Resolver.modelEntries),
// the resolver's order (resolve: every removal, every insertion, every matched pair, then postProcess's sort) with the branches of
// updateRemoval and updateInsertion, and the animation GlassContainerResolvedTransaction gives the update.
//
// From the reading (Glassier-Evidence Notes\SwiftUICore\GlassResolverFlow26B131.md), NOT VERIFIED by a run: changedOffsets
// builds Swift dictionaries, the resolver takes Entry values, sets and the container cache, which stop the judge. Each test lists
// its inputs and the reading's answer for them.

#include <Glassier/Components/GlassContainer.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Runtime/Transition.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components::GlassContainer;
using Runtime::GlassEffectIdentity;
using Runtime::NamespaceID;

namespace {

using Kind = CollectionChange::Kind;

const NamespaceID kSpace{7};

Item MakeItem(std::uint64_t implicit, Rect frame, const char* id = nullptr) {
    Item item;
    item.implicitID = implicit;
    item.frame = frame;
    if (id) item.explicitID = GlassEffectIdentity{id, kSpace};
    return item;
}

Runtime::Transaction Default() {
    Runtime::Transaction t;
    t.animation = Runtime::Animation::Default();
    return t;
}

// Two updates' model entries with their stable ids, as modelEntries gives them.
struct Updates {
    ResolvedIDs ids;
    StableID next = 1;
    std::uint32_t seed = 0;

    std::vector<Entry> Model(std::vector<Item> items, std::optional<double> spacing) {
        std::vector<Entry> entries = UpdatedStorage(std::move(items), spacing).entries;
        AssignStableIDs(entries, ids, next, ++seed);
        return entries;
    }
};

ResolverContext Context(double spacing) {
    ResolverContext context;
    context.defaultMaxDistance = spacing;
    context.containerSize = {300, 100};
    return context;
}

std::vector<StableID> StableIDs(const ResolverOutput& out) {
    std::vector<StableID> ids;
    for (const ResolvedEntry& e : out.entries) ids.push_back(e.entry.stableID);
    return ids;
}

void Run(Container& c, double seconds) {
    for (double t = 0.0; t < seconds - 1e-9; t += 1.0 / 60.0) c.Advance(1.0 / 60.0);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------
// The diff (EntryDiff).

TEST_CASE("ResolverFlow: changedOffsets walks both lists, a removal before an insertion unless the new id sits closer in the old "
          "list") {
    // Inputs: five pairs of id lists; the walk's answers from the reading (0x190732bb8).
    struct Case {
        std::vector<std::uint64_t> from, to;
        std::vector<std::size_t> removed, inserted;
    };
    const std::vector<Case> cases{
        {{1, 2, 3}, {1, 3, 4}, {1}, {2}},   // 2 is gone: removed; 4 is new: inserted at the end
        {{1, 2}, {2, 1}, {1}, {0}},         // a swap: 2 sits one ahead in the old list, as far as 1 in the new: inserted first
        {{1, 2}, {3, 1, 2}, {}, {0}},       // a new id before kept ones: inserted
        {{1, 2, 3}, {3, 1, 2}, {2}, {0}},   // 3 moved to the front: inserted there, removed at the end
        {{1, 2, 3}, {2, 3, 1}, {0}, {2}},   // 1 moved to the end: removed at the front, inserted at the end
        {{}, {5, 6}, {}, {0, 1}},
        {{5, 6}, {}, {0, 1}, {}},
    };
    for (const Case& c : cases) {
        const ChangedOffsets offsets = ChangedOffsetsOf(c.from, c.to);
        CHECK(offsets.removed == c.removed);
        CHECK(offsets.inserted == c.inserted);
    }
    CHECK(OffsetsToRanges(std::vector<std::size_t>{0, 1, 3, 5, 6}) ==
          std::vector<std::pair<std::size_t, std::size_t>>{{0, 2}, {3, 4}, {5, 7}});
    CHECK(OffsetsToRanges(std::vector<std::size_t>{}).empty());
}

TEST_CASE("ResolverFlow: formChanges gives at each position the removals, then an insertion, then the matched run to the next "
          "change") {
    CHECK(FormChanges(std::vector<std::uint64_t>{1, 2, 3}, std::vector<std::uint64_t>{1, 3, 4}) ==
          std::vector<CollectionChange>{{Kind::Matched, 0, 1, 0, 1}, {Kind::Removed, 1, 2, 0, 0}, {Kind::Matched, 2, 3, 1, 2},
                                        {Kind::Inserted, 0, 0, 2, 3}});
    CHECK(FormChanges(std::vector<std::uint64_t>{1, 2}, std::vector<std::uint64_t>{2, 1}) ==
          std::vector<CollectionChange>{{Kind::Inserted, 0, 0, 0, 1}, {Kind::Matched, 0, 1, 1, 2}, {Kind::Removed, 1, 2, 0, 0}});
    CHECK(FormChanges(std::vector<std::uint64_t>{1, 2, 3}, std::vector<std::uint64_t>{2, 3, 1}) ==
          std::vector<CollectionChange>{{Kind::Removed, 0, 1, 0, 0}, {Kind::Matched, 1, 3, 0, 2}, {Kind::Inserted, 0, 0, 2, 3}});
    CHECK(FormChanges(std::vector<std::uint64_t>{1, 2}, std::vector<std::uint64_t>{1, 3}) ==
          std::vector<CollectionChange>{{Kind::Matched, 0, 1, 0, 1}, {Kind::Removed, 1, 2, 0, 0}, {Kind::Inserted, 0, 0, 1, 2}});
    CHECK(FormChanges(std::vector<std::uint64_t>{}, std::vector<std::uint64_t>{}).empty());
}

// ---------------------------------------------------------------------------------------------------------------------------
// The stable ids (modelEntries, ResolvedIDs).

TEST_CASE("ResolverFlow: an entry keeps its stable id by its ModelID, else by an item's implicit identity; an id an earlier entry "
          "took is drawn anew") {
    // Inputs: "a" (implicit 1) and an anonymous glass (implicit 2); then reordered; then "a" renamed "z"; then two entries of
    // implicit 1 ("a" and "b").
    Updates u;
    const std::vector<Entry> first = u.Model({MakeItem(1, {0, 0, 44, 44}, "a"), MakeItem(2, {60, 0, 44, 44})}, 8.0);
    CHECK(first[0].stableID == 1);
    CHECK(first[1].stableID == 2);
    const std::vector<Entry> swapped = u.Model({MakeItem(2, {60, 0, 44, 44}), MakeItem(1, {0, 0, 44, 44}, "a")}, 8.0);
    CHECK(swapped[0].stableID == 2);
    CHECK(swapped[1].stableID == 1);
    const std::vector<Entry> renamed = u.Model({MakeItem(1, {0, 0, 44, 44}, "z")}, 8.0);
    CHECK(renamed[0].stableID == 1);
    const std::vector<Entry> twice = u.Model({MakeItem(1, {0, 0, 44, 44}, "z"), MakeItem(1, {60, 0, 44, 44}, "b")}, 8.0);
    REQUIRE(twice.size() == 2);
    CHECK(twice[0].stableID == 1);
    CHECK(twice[1].stableID == 3);

    // ModelID ==: an explicit id against none is not equal (unlike ModelID.matches).
    CHECK_FALSE(ModelIDEquals(EntryIDOf(MakeItem(1, {}, "a")), EntryIDOf(MakeItem(1, {}))));
    CHECK(ModelIDMatches(EntryIDOf(MakeItem(1, {}, "a")), EntryIDOf(MakeItem(1, {}))));
    CHECK(ModelIDEquals(EntryIDOf(MakeItem(1, {}, "a")), EntryIDOf(MakeItem(1, {}, "a"))));
}

// ---------------------------------------------------------------------------------------------------------------------------
// The resolver's order.

TEST_CASE("ResolverFlow: two entries that are each other's closest reuse: the removal records them, the insertion migrates the "
          "source's id, then updateMatched and reuseEntry") {
    // Inputs: spacing 60; "a" at (0, 0, 44, 44) replaced by "b" at (100, 0, 44, 44), both in namespace 7.
    Updates u;
    const std::vector<Entry> old = u.Model({MakeItem(1, {0, 0, 44, 44}, "a")}, 60.0);
    const std::vector<Entry> now = u.Model({MakeItem(2, {100, 0, 44, 44}, "b")}, 60.0);
    const ResolverOutput out = Resolve(old, now, Context(60.0), u.ids);
    REQUIRE(out.entries.size() == 1);
    CHECK(out.entries[0].resolution == Resolution::Reused);
    CHECK(out.entries[0].entry.stableID == old[0].stableID);
    CHECK(out.changed);
    CHECK_FALSE(out.materialized);
}

TEST_CASE("ResolverFlow: migrateID moves the source's id in the id table: the source's keys lose it, the entry's keys get it "
          "(updateID), so the update's model entries, made again, carry it") {
    // Inputs: as above. migrateID (0x19054bbf4, GlassMatching26B131.md): the source's existing id is removed under the source's
    // ModelID and its items' keys, updateID gives it to the entry, the entry's +248 becomes it. The change re-runs the update
    // (GraphHost.continueTransaction, GlassResolverFlow26B131.md), whose modelEntries finds the entry's keys.
    Updates u;
    const std::vector<Entry> old = u.Model({MakeItem(1, {0, 0, 44, 44}, "a")}, 60.0);
    std::vector<Entry> now = u.Model({MakeItem(2, {100, 0, 44, 44}, "b")}, 60.0);
    const StableID source = old[0].stableID;
    CHECK(now[0].stableID != source);
    const ResolverOutput out = Resolve(old, now, Context(60.0), u.ids, u.seed);
    REQUIRE(out.entries.size() == 1);
    CHECK(out.entries[0].entry.stableID == source);
    CHECK(u.ids.CurrentID(now[0]) == std::optional<StableID>(source));
    CHECK_FALSE(u.ids.CurrentID(old[0]).has_value());
    AssignStableIDs(now, u.ids, u.next, ++u.seed);
    CHECK(now[0].stableID == source);
}

TEST_CASE("ResolverFlow: a removal that matches is kept before any insertion is resolved; an insertion whose source stays matches "
          "without reuse; postProcess orders them by stable id") {
    // Inputs: spacing 100; "c" at (0, 0, 44, 44) stays, "a" at (170, 0, 44, 44) leaves, "b" at (80, 0, 44, 44) arrives. "a"'s
    // closest new entry is "b" (46 against 126), but "b"'s closest old one is "c" (36 against 46): no reuse.
    Updates u;
    const std::vector<Entry> old = u.Model({MakeItem(1, {0, 0, 44, 44}, "c"), MakeItem(2, {170, 0, 44, 44}, "a")}, 100.0);
    const std::vector<Entry> now = u.Model({MakeItem(1, {0, 0, 44, 44}, "c"), MakeItem(3, {80, 0, 44, 44}, "b")}, 100.0);
    const ResolverOutput out = Resolve(old, now, Context(100.0), u.ids);
    CHECK(out.changes == std::vector<CollectionChange>{{Kind::Matched, 0, 1, 0, 1}, {Kind::Removed, 1, 2, 0, 0},
                                                       {Kind::Inserted, 0, 0, 1, 2}});
    REQUIRE(out.entries.size() == 3);
    CHECK(StableIDs(out) == std::vector<StableID>{1, 2, 3});
    CHECK(out.entries[0].resolution == Resolution::Kept);
    CHECK(out.entries[1].resolution == Resolution::MatchedOut);
    CHECK(out.entries[2].resolution == Resolution::MatchedIn);
    // The removal's source "b" lies in an inserted range: (0, 0). The insertion's source "c" is kept: the offset c -> b.
    REQUIRE(out.entries[1].minOffset.has_value());
    CHECK(out.entries[1].minOffset->width == 0.0);
    REQUIRE(out.entries[2].minOffset.has_value());
    CHECK(out.entries[2].minOffset->width == 80.0);
    CHECK(out.changed);
    CHECK_FALSE(out.materialized);
}

TEST_CASE("ResolverFlow: an entry without a source materializes in or out and marks the update; identity appears without a mark; "
          "postProcess puts the materializing entries last") {
    Updates u;
    const std::vector<Entry> none = u.Model({}, 8.0);
    const std::vector<Entry> one = u.Model({MakeItem(1, {0, 0, 100, 40})}, 8.0);
    ResolverOutput in = Resolve(none, one, Context(8.0), u.ids);
    REQUIRE(in.entries.size() == 1);
    CHECK(in.entries[0].resolution == Resolution::MaterializeIn);
    CHECK(in.materialized);
    CHECK(in.changed);

    const ResolverOutput out = Resolve(one, none, Context(8.0), u.ids);
    REQUIRE(out.entries.size() == 1);
    CHECK(out.entries[0].resolution == Resolution::MaterializeOut);
    CHECK(out.materialized);

    Item identity = MakeItem(5, {0, 0, 100, 40});
    identity.transition = Runtime::GlassEffectTransition::Identity();
    const ResolverOutput plain = Resolve(none, u.Model({identity}, 8.0), Context(8.0), u.ids);
    REQUIRE(plain.entries.size() == 1);
    CHECK(plain.entries[0].resolution == Resolution::Inserted);
    CHECK_FALSE(plain.changed);
    CHECK_FALSE(plain.materialized);

    // "a" stays (id 6), "m" (.materialize, id 7) arrives before it in the storage: "a" first after the sort.
    Updates v;
    const std::vector<Entry> a = v.Model({MakeItem(1, {0, 0, 44, 44}, "a")}, 8.0);
    Item m = MakeItem(2, {200, 0, 44, 44});
    m.transition = Runtime::GlassEffectTransition::Materialize();
    const ResolverOutput sorted = Resolve(a, v.Model({m, MakeItem(1, {0, 0, 44, 44}, "a")}, 8.0), Context(8.0), v.ids);
    REQUIRE(sorted.entries.size() == 2);
    CHECK(sorted.entries[0].resolution == Resolution::Kept);
    CHECK(sorted.entries[1].resolution == Resolution::MaterializeIn);
    CHECK(sorted.entries[0].entry.stableID < sorted.entries[1].entry.stableID);

    // Nothing on either side: no step runs.
    CHECK(Resolve(none, none, Context(8.0), u.ids).entries.empty());
}

// ---------------------------------------------------------------------------------------------------------------------------
// The animation of the update (GlassContainerResolvedTransaction).

TEST_CASE("ResolverFlow: at rest the transaction passes; animating after a materialize, Animation.default becomes the critically "
          "damped spring; otherwise the transition spring, and a transaction without animation takes the entries' fallback") {
    const ResolvedPhase rest;
    CHECK(ResolvedTransactionAnimation(Default(), rest).IsDefault());
    const ResolvedPhase materialized{true, true, std::nullopt};
    const Runtime::Animation critical = ResolvedTransactionAnimation(Default(), materialized);
    CHECK(critical.Parameters().dampingFraction == 1.0);
    CHECK(critical.Parameters().response == doctest::Approx(0.5));
    const ResolvedPhase animating{true, false, std::nullopt};
    const Runtime::Animation spring = ResolvedTransactionAnimation(Default(), animating);
    CHECK(spring.Parameters().dampingFraction == ContainerAnimation(Default()).Parameters().dampingFraction);
    const ResolvedPhase fallback{true, false, Runtime::Animation::Spring(0.25, 1.0)};
    CHECK(ResolvedTransactionAnimation(Runtime::Transaction{}, fallback).Parameters().response == 0.25);
    Runtime::Transaction disabled;
    disabled.disablesAnimations = true;
    CHECK_FALSE(ResolvedTransactionAnimation(disabled, fallback).Animates());
    Runtime::Transaction other;
    other.animation = Runtime::Animation::Spring(0.3, 0.9);
    CHECK(ResolvedTransactionAnimation(other, materialized).Parameters().response == 0.3);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The container over time.

TEST_CASE("ResolverFlow: a reused morph is one element under the source's id that moves at once, without a start delay") {
    // Inputs: spacing 60, a 300 x 100 container; "a" at (0, 0, 44, 44) then "b" at (100, 0, 44, 44) with Animation.default.
    int scheduled = 0;
    Container c({60.0, {300, 100}, 1.0}, [&](double, std::function<void()>) { return static_cast<std::uint64_t>(++scheduled); });
    c.Update({MakeItem(1, {0, 0, 44, 44}, "a")}, Runtime::Transaction{});
    const StableID source = c.Frame().elements.at(0).stableID;
    c.Update({MakeItem(2, {100, 0, 44, 44}, "b")}, Default());
    ContainerFrame f = c.Frame();
    REQUIRE(f.elements.size() == 1);
    CHECK(f.elements[0].stableID == source);
    CHECK(f.elements[0].transition == FrameElement::Transition::None);
    CHECK_FALSE(f.elements[0].startDelay.has_value());
    CHECK(scheduled == 0);
    CHECK(f.elements[0].frame.x == 0.0);
    Run(c, 0.1);
    CHECK(c.Frame().elements[0].frame.x > 0.0);
    Run(c, 2.0);
    CHECK(c.Frame().elements[0].frame.x == 100.0);
    CHECK_FALSE(c.Animating());
}

TEST_CASE("ResolverFlow: an insertion matched to a kept neighbour starts at a fifth of its size, transparent and blurred, held "
          "until its start delay, then grows on the container's spring") {
    // Inputs: spacing 100; "c" at (0, 0, 44, 44) stays, "b" arrives at (80, 0, 44, 44) with Animation.default.
    std::vector<std::function<void()>> actions;
    std::vector<double> delays;
    Container c({100.0, {300, 100}, 1.0}, [&](double delay, std::function<void()> action) {
        delays.push_back(delay);
        actions.push_back(std::move(action));
        return static_cast<std::uint64_t>(actions.size());
    });
    c.Update({MakeItem(1, {0, 0, 44, 44}, "c")}, Runtime::Transaction{});
    c.Update({MakeItem(1, {0, 0, 44, 44}, "c"), MakeItem(2, {80, 0, 44, 44}, "b")}, Default());
    ContainerFrame f = c.Frame();
    REQUIRE(f.elements.size() == 2);
    const FrameElement& b = f.elements[1];
    CHECK(b.transition == FrameElement::Transition::Matched);
    CHECK(b.scaleFactor == 1.0);
    CHECK(b.contentOpacity == 0.0);
    CHECK(b.contentBlurRadius == 10.0);
    CHECK(b.frame.width == doctest::Approx(44.0 * 0.2));
    CHECK(b.frame.x == doctest::Approx(80.0 + 22.0 - 4.4));
    REQUIRE(b.startDelay.has_value());
    CHECK(*b.startDelay == doctest::Approx(0.1 + 80.0 / std::sqrt(100000.0) * 0.4));
    REQUIRE(delays.size() == 1);
    CHECK(b.scalePulse.has_value());
    CHECK(b.translationKick.has_value());
    Run(c, 0.1);
    CHECK(c.Frame().elements[1].contentOpacity == 0.0);   // held (ScheduledHold)
    Runtime::WithTransaction(Default(), [&] { actions[0](); });
    Run(c, 0.1);
    CHECK(c.Frame().elements[1].contentOpacity > 0.0);
    Run(c, 2.0);
    f = c.Frame();
    CHECK(f.elements[1].contentOpacity == 1.0);
    CHECK(f.elements[1].frame.width == 44.0);
    CHECK(f.elements[1].transition == FrameElement::Transition::None);
}

TEST_CASE("ResolverFlow: a kept entry moved at rest follows Animation.default, which does not overshoot; a materialize follows the "
          "critically damped spring") {
    Container c({std::nullopt, {300, 100}, 1.0});
    c.Update({MakeItem(1, {0, 0, 44, 44})}, Runtime::Transaction{});
    c.Update({MakeItem(1, {50, 0, 44, 44})}, Default());
    double most = 0.0;
    for (int k = 0; k < 120; ++k) {
        c.Advance(1.0 / 60.0);
        most = std::max(most, c.Frame().elements.at(0).frame.x);
    }
    CHECK(most == 50.0);

    Container m({std::nullopt, {300, 100}, 1.0});
    m.Update({}, Runtime::Transaction{});
    m.Update({MakeItem(1, {0, 0, 100, 40})}, Default());
    double brightest = 0.0;
    for (int k = 0; k < 120; ++k) {
        m.Advance(1.0 / 60.0);
        brightest = std::max(brightest, m.Frame().elements.at(0).contentOpacity);
    }
    CHECK(brightest == 1.0);
}

TEST_CASE("ResolverFlow: an entry still leaving is dropped by the next change; the elements follow postProcess's order") {
    Container c({std::nullopt, {300, 100}, 1.0});
    c.Update({MakeItem(1, {0, 0, 100, 40})}, Runtime::Transaction{});
    c.Update({}, Default());
    REQUIRE(c.Frame().elements.size() == 1);
    CHECK(c.Frame().elements[0].leaving);
    Run(c, 0.05);
    c.Update({MakeItem(2, {200, 0, 44, 44})}, Default());
    ContainerFrame f = c.Frame();
    REQUIRE(f.elements.size() == 1);
    CHECK(f.elements[0].id.implicitID == 2);

    Container o({std::nullopt, {300, 100}, 1.0});
    o.Update({MakeItem(1, {0, 0, 44, 44}, "a")}, Runtime::Transaction{});
    Item m = MakeItem(2, {200, 0, 44, 44});
    m.transition = Runtime::GlassEffectTransition::Materialize();
    o.Update({m, MakeItem(1, {0, 0, 44, 44}, "a")}, Default());
    f = o.Frame();
    REQUIRE(f.elements.size() == 2);
    CHECK(f.elements[0].id.implicitID == 1);
    CHECK(f.elements[1].transition == FrameElement::Transition::MaterializeIn);
}
