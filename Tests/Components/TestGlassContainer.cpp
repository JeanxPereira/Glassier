// The glass container (M4 Stage 4), headless: the items grouped into entries (the union), the resolver's matching, materializing
// and identity, the timing, and the frames the container gives GlassHost::ComposeContainer.
//
// Judged: the functions that run under `re judge` are checked bit for bit against Apple's code. Glassier-Evidence's
// Tools\Glass\GlassContainerCases.py writes GlassierReferences\SwiftUICore\GlassContainer\*.txt (gitignored): CGRectUnion,
// CGRectEqualToRect, resolvedDistance(from:to:pixelLength:), GlassAppearanceScaleEffect.effectValue(size:), Appearance.advance,
// Effect.resolvedSmoothness and TranslationKick.kickDistance. Without the files those cases print NOT VERIFIED and fail.
//
// From the reading, NOT VERIFIED by a run (Swift values, AttributeGraph and the container cache stop the judge; the notes say
// where): the grouping (Item.entryID, appendToExistingEntry, appendToNewEntry, UpdatedContainerStorage.value, the matches),
// Entry.matchedConfig and Entry.transition, supportsMatching, geometryResult, sourceElement, canMatchEntry, canMaterializeEntry,
// resolvedMinOffset, the settings' constants, Appearance.init, the transition animation and the entry shape animation. Each test
// below lists its inputs.

#include <Glassier/Components/GlassContainer.h>
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/Transition.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components::GlassContainer;
using Runtime::GlassEffectIdentity;
using Runtime::GlassEffectTransition;
using Runtime::NamespaceID;

namespace {

double Number(const std::string& text) {
    return std::strtod(text.c_str(), nullptr);
}

// The case file's lines, split into tokens; empty (and NOT VERIFIED printed) when the file is absent.
std::vector<std::vector<std::string>> Cases(const char* name) {
    std::vector<std::vector<std::string>> out;
    const std::string relative = std::string("SwiftUICore/GlassContainer/") + name;
    const auto file = AppleResource(relative.c_str());
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/" << relative << " is absent\n";
        return out;
    }
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::vector<std::string> tokens;
        std::string token;
        while (fields >> token) tokens.push_back(token);
        out.push_back(std::move(tokens));
    }
    return out;
}

Rect RectAt(const std::vector<std::string>& t, std::size_t i) {
    return {Number(t[i]), Number(t[i + 1]), Number(t[i + 2]), Number(t[i + 3])};
}

Item MakeItem(std::uint64_t implicit, Rect frame) {
    Item item;
    item.implicitID = implicit;
    item.frame = frame;
    return item;
}

const NamespaceID kSpace{7};
const NamespaceID kOther{8};

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------
// Judged.

TEST_CASE("GlassContainer: CGRectUnion and CGRectEqualToRect against CoreGraphics, bit for bit") {
    const auto unions = Cases("RectUnion.txt");
    for (const auto& t : unions) {
        const Rect r = RectUnion(RectAt(t, 0), RectAt(t, 4));
        INFO(t[0] << " " << t[1] << " " << t[2] << " " << t[3] << " | " << t[4] << " " << t[5] << " " << t[6] << " " << t[7]);
        CHECK(Bits(r.x) == Bits(FromBits(t[8])));
        CHECK(Bits(r.y) == Bits(FromBits(t[9])));
        CHECK(Bits(r.width) == Bits(FromBits(t[10])));
        CHECK(Bits(r.height) == Bits(FromBits(t[11])));
    }
    const auto equals = Cases("RectEqual.txt");
    for (const auto& t : equals) {
        INFO(t[0] << " " << t[1] << " " << t[2] << " " << t[3] << " | " << t[4] << " " << t[5] << " " << t[6] << " " << t[7]);
        CHECK(RectEqualToRect(RectAt(t, 0), RectAt(t, 4)) == (t[8] == "1"));
    }
    if (!unions.empty()) CHECK(unions.size() == 12);
    if (!equals.empty()) CHECK(equals.size() == 6);
}

TEST_CASE("GlassContainer: resolvedDistance(from:to:pixelLength:) against SwiftUICore, bit for bit") {
    const auto cases = Cases("Distance.txt");
    for (const auto& t : cases) {
        INFO(t[0] << " " << t[1] << " " << t[2] << " " << t[3] << " -> " << t[4] << " " << t[5] << " " << t[6] << " " << t[7]
                  << " at " << t[8]);
        const double distance = ResolvedDistance(RectAt(t, 0), RectAt(t, 4), Number(t[8])), apple = FromBits(t[9]);
        // The bits of what is not a number are the C library's own.
        CHECK((std::isnan(apple) ? std::isnan(distance) : Bits(distance) == Bits(apple)));
    }
    if (!cases.empty()) CHECK(cases.size() == 17);
}

TEST_CASE("GlassContainer: GlassAppearanceScaleEffect.effectValue(size:) against SwiftUICore, bit for bit") {
    const auto cases = Cases("ScaleEffect.txt");
    for (const auto& t : cases) {
        const std::array<double, 9> m = AppearanceScaleEffect(Number(t[0]), MaterializeAppearanceSettings(), {Number(t[1]), Number(t[2])});
        INFO("factor " << t[0] << " size " << t[1] << " x " << t[2]);
        for (int i = 0; i < 9; ++i) CHECK(Bits(m[i]) == Bits(FromBits(t[3 + i])));
    }
    if (!cases.empty()) CHECK(cases.size() == 11);
}

TEST_CASE("GlassContainer: Appearance.advance(from:transition:) against SwiftUICore, bit for bit") {
    const auto cases = Cases("Advance.txt");
    const Components::GlassContainer::Appearance still = AppearanceInit();
    Components::GlassContainer::Appearance pending;
    pending.factor = 0.25;
    pending.pending = 0.75;
    pending.opacity = 7.0;
    pending.blurRadius = 8.0;
    pending.settings = {1.2, 16.0, 16.0, 0.9};
    for (const auto& t : cases) {
        Components::GlassContainer::Appearance a = t[0] == "0" ? still : pending;
        const auto phase = static_cast<Runtime::TransitionPhase>(std::stoi(t[1]));
        std::optional<GlassEffectTransition> transition;
        if (t[2] == "materialize") transition = GlassEffectTransition::Materialize();
        if (t[2] == "materializeDisabled") transition = GlassEffectTransition::Materialize(Runtime::GlassContentEffect::Disabled);
        if (t[2] == "matchedGeometry") transition = GlassEffectTransition::MatchedGeometry();
        if (t[2] == "identity") transition = GlassEffectTransition::Identity();
        AdvanceAppearance(a, phase, transition);
        INFO("appearance " << t[0] << " phase " << t[1] << " " << t[2]);
        CHECK(Bits(a.factor) == Bits(FromBits(t[3])));
        // +8 and its nil byte (+0x10): Apple leaves the stale +8 bits under a nil.
        if (std::stoull(t[5], nullptr, 16) & 1) {
            CHECK_FALSE(a.pending.has_value());
        } else {
            REQUIRE(a.pending.has_value());
            CHECK(Bits(*a.pending) == Bits(FromBits(t[4])));
        }
        CHECK(Bits(a.opacity) == Bits(FromBits(t[6])));
        CHECK(Bits(a.blurRadius) == Bits(FromBits(t[7])));
        CHECK(Bits(a.settings.scaleMaximum) == Bits(FromBits(t[8])));
        CHECK(Bits(a.settings.deltaX) == Bits(FromBits(t[9])));
        CHECK(Bits(a.settings.deltaY) == Bits(FromBits(t[10])));
        CHECK(Bits(a.settings.blurRadius) == Bits(FromBits(t[11])));
    }
    if (!cases.empty()) CHECK(cases.size() == 30);
}

TEST_CASE("GlassContainer: Effect.resolvedSmoothness and TranslationKick.kickDistance against SwiftUICore, bit for bit") {
    const auto smoothness = Cases("Smoothness.txt");
    for (const auto& t : smoothness) {
        const Smoothness s = ResolvedSmoothness(std::nullopt, {static_cast<std::uint8_t>(std::stoi(t[0])), Number(t[1])});
        CHECK(s.function == std::stoi(t[2]));
        CHECK(Bits(s.value) == Bits(FromBits(t[3])));
    }
    const auto kicks = Cases("KickDistance.txt");
    for (const auto& t : kicks) {
        const double divisor = Number(t[0]);
        const std::size_t count = std::stoul(t[1]);
        std::vector<Size> vectors;
        for (std::size_t i = 0; i < count; ++i) vectors.push_back({Number(t[2 + 2 * i]), Number(t[3 + 2 * i])});
        const Size d = KickDistance(vectors, divisor);
        INFO("count " << count);
        CHECK(Bits(d.width) == Bits(FromBits(t[2 + 2 * count])));
        CHECK(Bits(d.height) == Bits(FromBits(t[3 + 2 * count])));
    }
    if (!smoothness.empty()) CHECK(smoothness.size() == 4);
    if (!kicks.empty()) CHECK(kicks.size() == 5);
}

// ---------------------------------------------------------------------------------------------------------------------------
// From the reading.

TEST_CASE("GlassContainer: the union groups by variant, isEnabled, union id and namespace; an entry takes its first item's glass "
          "and shape; one hidden member hides the union") {
    // Inputs: three items, two in the union "u" of kSpace, a third alone; the second of the union a rounded rectangle.
    Item a = MakeItem(1, {0, 0, 100, 40});
    a.unionID = GlassEffectIdentity{"u", kSpace};
    Item b = MakeItem(2, {150, 0, 60, 40});
    b.unionID = GlassEffectIdentity{"u", kSpace};
    b.shape.cornerRadius = 12.0;
    Item c = MakeItem(3, {0, 60, 44, 44});
    Storage s = UpdatedStorage({a, b, c}, std::nullopt);
    REQUIRE(s.entries.size() == 2);
    CHECK(s.entries[0].id.kind == ModelID::Case::Group);
    CHECK(s.entries[0].items.size() == 2);
    CHECK_FALSE(s.entries[0].shape.cornerRadius.has_value());
    CHECK(s.entries[1].id.kind == ModelID::Case::Item);
    const std::optional<Rect> u = ShapeBounds(s.entries[0]);
    REQUIRE(u.has_value());
    CHECK(u->x == 0.0);
    CHECK(u->width == 210.0);

    // The same union id in another namespace, another variant or disabled: another entry.
    Item d = b;
    d.unionID = GlassEffectIdentity{"u", kOther};
    Item e = b;
    e.glass.configuration.Variant = Material::Recipe::GlassVariant::Clear;
    Item f = b;
    f.isEnabled = false;
    CHECK(UpdatedStorage({a, d}, std::nullopt).entries.size() == 2);
    CHECK(UpdatedStorage({a, e}, std::nullopt).entries.size() == 2);
    CHECK(UpdatedStorage({a, f}, std::nullopt).entries.size() == 2);

    // A hidden member hides the union, and its siblings' seeds rise by one.
    Item h = b;
    h.hidden = true;
    s = UpdatedStorage({a, h, c}, std::nullopt);
    REQUIRE(s.entries.size() == 2);
    CHECK(s.entries[0].isHidden);
    CHECK(s.entries[0].items[0].hidden);
    CHECK(s.entries[0].items[0].seed == 1);
    CHECK_FALSE(s.entries[1].isHidden);

    // Items without union join only an entry of their own implicit identity (an explicit id must agree too).
    Item g1 = MakeItem(5, {0, 0, 10, 10});
    Item g2 = MakeItem(5, {20, 0, 10, 10});
    CHECK(UpdatedStorage({g1, g2}, std::nullopt).entries.size() == 1);
    g2.explicitID = GlassEffectIdentity{"x", kSpace};
    CHECK(UpdatedStorage({g1, g2}, std::nullopt).entries.size() == 2);
}

TEST_CASE("GlassContainer: ModelID.matches, Entry.matches and Storage.matches") {
    // Inputs: an item with an explicit id matches another implicit identity with the same id and namespace; one explicit id
    // against none compares the implicit identities.
    Item a = MakeItem(1, {0, 0, 10, 10});
    a.explicitID = GlassEffectIdentity{"x", kSpace};
    Item b = MakeItem(2, {0, 0, 10, 10});
    b.explicitID = GlassEffectIdentity{"x", kSpace};
    CHECK(ModelIDMatches(EntryIDOf(a), EntryIDOf(b)));
    b.explicitID = GlassEffectIdentity{"x", kOther};
    CHECK_FALSE(ModelIDMatches(EntryIDOf(a), EntryIDOf(b)));
    Item c = MakeItem(1, {5, 5, 10, 10});
    CHECK(ModelIDMatches(EntryIDOf(a), EntryIDOf(c)));
    CHECK(ModelIDMatches(ModelID{}, ModelID{}));
    CHECK_FALSE(ModelIDMatches(ModelID{}, EntryIDOf(c)));

    const Storage s1 = UpdatedStorage({a}, 8.0);
    const Storage s2 = UpdatedStorage({c}, 8.0);
    CHECK(StorageMatches(s1, s2));
    Item d = MakeItem(9, {5, 5, 10, 10});
    CHECK_FALSE(StorageMatches(s1, UpdatedStorage({d}, 8.0)));
    CHECK_FALSE(StorageMatches(s1, UpdatedStorage({a, d}, 8.0)));
}

TEST_CASE("GlassContainer: Entry.unionBounds skips null and NaN rectangles and keeps CGRectUnion's standardization") {
    const std::vector<Rect> anchors{{0, -5, 44, 44}, RectNull(), {NAN, 0, 10, 10}, {0, 60, 200, 44}};
    const Rect r = UnionBounds(anchors);
    CHECK(r.x == 0.0);
    CHECK(r.y == -5.0);
    CHECK(r.width == 200.0);
    CHECK(r.height == 109.0);
    CHECK(RectIsNull(UnionBounds({})));
    const std::vector<Rect> flipped{{0, 0, -10, -10}, {5, 5, 10, 10}};
    const Rect f = UnionBounds(flipped);
    CHECK(f.x == -10.0);
    CHECK(f.width == 25.0);
}

TEST_CASE("GlassContainer: Entry.matchedConfig and Entry.transition") {
    // Inputs: items with no TransitionKey, .matchedGeometry, .materialize, .identity.
    Entry e;
    CHECK_FALSE(MatchedConfig(e).has_value());
    CHECK_FALSE(EntryTransition(e).has_value());
    e.items.push_back(MakeItem(1, {}));
    REQUIRE(MatchedConfig(e).has_value());
    CHECK(*MatchedConfig(e) == MatchedGeometryConfiguration{0, 0.0, 1});
    CHECK_FALSE(MatchedConfig(e)->MaxDistance().has_value());
    CHECK(*EntryTransition(e) == GlassEffectTransition::MatchedGeometry());
    e.items[0].transition = GlassEffectTransition::Materialize();
    CHECK_FALSE(MatchedConfig(e).has_value());
    CHECK(*EntryTransition(e) == GlassEffectTransition::Materialize());
    e.items[0].transition = GlassEffectTransition::Identity();
    CHECK_FALSE(MatchedConfig(e).has_value());
    CHECK(*EntryTransition(e) == GlassEffectTransition::Identity());
    e.items[0].transition = GlassEffectTransition::MatchedGeometry();
    CHECK(*MatchedConfig(e) == MatchedGeometryConfiguration{0, 0.0, 1});
}

TEST_CASE("GlassContainer: matching takes the closest candidate of the namespace within the container's spacing, never one a "
          "third of the target's area that barely overlaps") {
    // Inputs: a target (150, 0, 60, 40) with glassEffectID "b" in kSpace; candidates "a" in kSpace at (0, 0, 100, 40) (gap 50)
    // and (100, 0, 44, 40) (gap 6), "c" in kOther at (205, 0, 10, 40) (overlap); spacing 8 then 60.
    auto withID = [](Item item, const char* id, NamespaceID ns) {
        item.explicitID = GlassEffectIdentity{id, ns};
        return item;
    };
    const Storage targetStorage = UpdatedStorage({withID(MakeItem(10, {150, 0, 60, 40}), "b", kSpace)}, 8.0);
    const Entry& target = targetStorage.entries[0];
    const Storage old = UpdatedStorage({withID(MakeItem(1, {0, 0, 100, 40}), "a", kSpace), withID(MakeItem(2, {100, 0, 44, 40}), "a2", kSpace),
                                        withID(MakeItem(3, {205, 0, 10, 40}), "c", kOther)},
                                       8.0);
    ResolverContext context;
    context.defaultMaxDistance = 8.0;
    context.containerSize = {300, 100};
    std::optional<SourceResult> source = SourceElement(target, old.entries, context);
    REQUIRE(source.has_value());
    CHECK(source->index == 1);
    CHECK(source->geometry.distance == 6.0);
    REQUIRE(source->geometry.offset.has_value());
    CHECK(source->geometry.offset->width == 180.0 - 122.0);

    // Only the far one within 60: still the closest kept; with only the far one at spacing 8, none (HasCloseElement).
    const Storage far = UpdatedStorage({withID(MakeItem(1, {0, 0, 100, 40}), "a", kSpace)}, 8.0);
    CHECK_FALSE(SourceElement(target, far.entries, context).has_value());
    context.defaultMaxDistance = 60.0;
    CHECK(SourceElement(target, far.entries, context).has_value());

    // Without explicit ids on either side, the namespaces need not agree; with one on one side only, no match.
    const Storage plain = UpdatedStorage({MakeItem(20, {150, 0, 60, 40})}, 8.0);
    const Storage plainOld = UpdatedStorage({MakeItem(21, {100, 0, 44, 40})}, 8.0);
    CHECK(SourceElement(plain.entries[0], plainOld.entries, context).has_value());
    CHECK_FALSE(SourceElement(plain.entries[0], far.entries, context).has_value());

    // The area rule: a target three times the candidate's area or more, apart or overlapping by less than half, is skipped.
    const Storage big = UpdatedStorage({MakeItem(30, {0, 0, 120, 40})}, 8.0);
    const Storage small = UpdatedStorage({MakeItem(31, {125, 0, 40, 40})}, 8.0);
    CHECK_FALSE(SourceElement(big.entries[0], small.entries, context).has_value());
    CHECK(SourceElement(small.entries[0], big.entries, context).has_value());

    // A disabled entry, an identity-flagged glass and a .materialize transition do not match.
    Item disabled = MakeItem(40, {150, 0, 60, 40});
    disabled.isEnabled = false;
    CHECK_FALSE(SupportsMatching(UpdatedStorage({disabled}, 8.0).entries[0]));
    Item identity = MakeItem(41, {150, 0, 60, 40});
    identity.glass = IdentityGlass(identity.glass);
    CHECK_FALSE(SupportsMatching(UpdatedStorage({identity}, 8.0).entries[0]));
    Item materialize = MakeItem(42, {150, 0, 60, 40});
    materialize.transition = GlassEffectTransition::Materialize();
    CHECK_FALSE(SupportsMatching(UpdatedStorage({materialize}, 8.0).entries[0]));
}

TEST_CASE("GlassContainer: geometryResult's flag and offset, resolvedMinOffset and the start delay") {
    // Inputs: apart (0, 0, 44, 44) -> (100, 0, 44, 44); overlapping by a quarter (0, 0, 40, 40) -> (30, 0, 40, 40); container
    // 300 x 100, the default TransitionSettings.
    ResolverContext context;
    context.containerSize = {300, 100};
    const Storage s = UpdatedStorage({MakeItem(1, {0, 0, 44, 44}), MakeItem(2, {100, 0, 44, 44}), MakeItem(3, {0, 0, 40, 40}), MakeItem(4, {30, 0, 40, 40})}, 8.0);
    const GeometryResult apart = EntryGeometryResult(s.entries[0], s.entries[1], context);
    CHECK(apart.flag);
    REQUIRE(apart.offset.has_value());
    CHECK(apart.offset->width == 100.0);
    CHECK(apart.offset->height == 0.0);
    CHECK(apart.distance == 56.0);
    const GeometryResult overlap = EntryGeometryResult(s.entries[2], s.entries[3], context);
    CHECK(overlap.flag);   // 1600 * 0.5 > 400
    CHECK_FALSE(overlap.offset.has_value());

    // resolvedMinOffset over the changes: an insertion's source outside the removed ranges gives the offset, inside them nil; a
    // removal's source inside an inserted range gives (0, 0), outside nil.
    const SourceResult result{0, apart};
    const std::vector<CollectionChange> kept{{CollectionChange::Kind::Matched, 0, 1, 0, 1}};
    const std::vector<CollectionChange> removedFirst{{CollectionChange::Kind::Removed, 0, 1, 0, 0}};
    const std::vector<CollectionChange> insertedFirst{{CollectionChange::Kind::Inserted, 0, 0, 0, 1}};
    const std::optional<Size> insertion = ResolvedMinOffset(result, false, kept);
    REQUIRE(insertion.has_value());
    CHECK(insertion->width == 100.0);
    CHECK_FALSE(ResolvedMinOffset(result, false, removedFirst).has_value());
    CHECK_FALSE(ResolvedMinOffset(result, true, kept).has_value());
    const std::optional<Size> removal = ResolvedMinOffset(result, true, insertedFirst);
    REQUIRE(removal.has_value());
    CHECK(removal->width == 0.0);
    CHECK(removal->height == 0.0);
    CHECK_FALSE(ResolvedMinOffset({0, overlap}, false, kept).has_value());
    // 0.1 + min(0.2, 100 / sqrt(300^2 + 100^2) * 0.4)
    const double delay = Runtime::GlassMatchedEntryStartDelay({insertion->width, insertion->height}, context.containerSize,
                                                              Runtime::GlassContainerTransitionSettings::Default());
    CHECK(delay == doctest::Approx(0.1 + 100.0 / std::sqrt(100000.0) * 0.4));
}

TEST_CASE("GlassContainer: canMaterializeEntry excludes identity and a removal whose items moved; canMatchEntry needs a matched "
          "configuration") {
    // Inputs: an entry of .identity, one of no key (matchedGeometry), a removal whose stable id is taken by a new entry.
    Entry plain;
    plain.items.push_back(MakeItem(1, {}));
    plain.stableID = 5;
    Entry identity = plain;
    identity.items[0].transition = GlassEffectTransition::Identity();
    CHECK_FALSE(CanMaterializeEntry(identity, false, {}));
    CHECK(CanMaterializeEntry(plain, false, {}));
    CHECK(CanMaterializeEntry(plain, true, {}));
    Entry taker;
    taker.items.push_back(MakeItem(9, {}));
    taker.stableID = 5;
    const std::vector<Entry> newer{taker};
    CHECK_FALSE(CanMaterializeEntry(plain, true, newer));
    taker.stableID = 6;
    taker.items[0].implicitID = 1;
    const std::vector<Entry> moved{taker};
    CHECK_FALSE(CanMaterializeEntry(plain, true, moved));

    CHECK(CanMatchEntry(plain, false, true, false, false));
    CHECK(CanMatchEntry(plain, true, true, false, false));
    CHECK_FALSE(CanMatchEntry(plain, true, true, false, true));
    CHECK_FALSE(CanMatchEntry(plain, true, true, true, false));
    CHECK_FALSE(CanMatchEntry(identity, false, true, false, false));

    // containsItemsInEntry: a new entry with the stable id (unless allowSelf) or one of the items.
    taker.stableID = 5;
    taker.items[0].implicitID = 9;
    CHECK(ContainsItemsInEntry(plain, false, std::vector<Entry>{taker}));
    CHECK_FALSE(ContainsItemsInEntry(plain, true, std::vector<Entry>{taker}));
    taker.stableID = 6;
    CHECK_FALSE(ContainsItemsInEntry(plain, false, std::vector<Entry>{taker}));
    taker.items[0].implicitID = 1;
    CHECK(ContainsItemsInEntry(plain, true, std::vector<Entry>{taker}));
}

TEST_CASE("GlassContainer: Animation.default becomes Spring(duration: 0.5, bounce: 0.3); the entry shape takes its first item's "
          "animation when the transaction has none") {
    Runtime::Transaction t;
    t.animation = Runtime::Animation::Default();
    const Runtime::Animation a = ContainerAnimation(t);
    REQUIRE(a.Animates());
    CHECK(Bits(a.Parameters().response) == Bits(0.5000000000000001));
    CHECK(Bits(a.Parameters().dampingFraction) == Bits(0.7000000000000002));
    CHECK_FALSE(a.IsDefault());
    const Runtime::Animation critical = ResolvedTransitionAnimation(Runtime::GlassContainerTransitionSettings::Default(), true);
    CHECK(critical.Parameters().response == doctest::Approx(0.5));
    CHECK(critical.Parameters().dampingFraction == 1.0);

    t.animation = Runtime::Animation::Spring(0.3, 0.9);
    CHECK(ContainerAnimation(t).Parameters().response == 0.3);

    Entry e;
    e.items.push_back(MakeItem(1, {}));
    e.items.push_back(MakeItem(2, {}));
    e.items[1].animation = Runtime::Animation::Spring(0.25, 1.0);
    Runtime::Transaction none;
    CHECK(EntryShapeAnimation(e, none).Parameters().response == 0.25);
    none.disablesAnimations = true;
    CHECK_FALSE(EntryShapeAnimation(e, none).Animates());
}

TEST_CASE("GlassContainer: the appearance scale grows an entry's frame about its centre (AppearanceGeometry)") {
    // Inputs: a 100 x 40 entry at (10, 20), factors 1 and 0.5; a 44 x 44 one at factor 1.
    const Rect full = AppearanceFrame({10, 20, 100, 40}, 1.0, MaterializeAppearanceSettings());
    CHECK(full.x == doctest::Approx(2.0));
    CHECK(full.y == doctest::Approx(16.0));
    CHECK(full.width == doctest::Approx(116.0));
    CHECK(full.height == doctest::Approx(48.0));
    const Rect half = AppearanceFrame({0, 0, 100, 40}, 0.5, MaterializeAppearanceSettings());
    CHECK(half.x == doctest::Approx(-4.0));
    CHECK(half.width == doctest::Approx(108.0));
    const Rect square = AppearanceFrame({0, 0, 44, 44}, 1.0, MaterializeAppearanceSettings());
    CHECK(square.x == doctest::Approx(-4.4));
    CHECK(square.width == doctest::Approx(52.8));
    const Rect rest = AppearanceFrame({10, 20, 100, 40}, 0.0, MaterializeAppearanceSettings());
    CHECK(rest.x == 10.0);
    CHECK(rest.width == 100.0);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The container over time.

namespace {

Runtime::Transaction Default() {
    Runtime::Transaction t;
    t.animation = Runtime::Animation::Default();
    return t;
}

void Run(Container& c, double seconds) {
    for (double t = 0.0; t < seconds - 1e-9; t += 1.0 / 60.0) c.Advance(1.0 / 60.0);
}

} // namespace

TEST_CASE("GlassContainer: a materialize in starts scaled, transparent, blurred and on the start glass, and settles at rest") {
    Container c({std::nullopt, {300, 100}, 1.0});
    c.Update({}, Runtime::Transaction{});
    c.Update({MakeItem(1, {10, 20, 100, 40})}, Default());
    ContainerFrame f = c.Frame();
    REQUIRE(f.elements.size() == 1);
    const FrameElement& e = f.elements[0];
    CHECK(e.transition == FrameElement::Transition::MaterializeIn);
    CHECK(e.scaleFactor == 1.0);
    CHECK(e.contentOpacity == 0.0);
    CHECK(e.contentBlurRadius == 10.0);
    CHECK(e.materializeProgress == 0.0);
    REQUIRE(e.startGlass.has_value());
    CHECK(e.startGlass->setOptions == (kIdentityOption | kForceColorResolutionOption));
    CHECK(e.frame.width == doctest::Approx(116.0));
    REQUIRE(f.contentEffect.has_value());
    CHECK(*f.contentEffect == ContentEffect::Clip);
    CHECK(f.smoothness == Smoothness{0, 8.0});
    Run(c, 2.0);
    f = c.Frame();
    REQUIRE(f.elements.size() == 1);
    CHECK(f.elements[0].scaleFactor == 0.0);
    CHECK(f.elements[0].contentOpacity == 1.0);
    CHECK(f.elements[0].materializeProgress == 1.0);
    CHECK(f.elements[0].frame.width == 100.0);
    CHECK_FALSE(f.contentEffect.has_value());
    CHECK_FALSE(c.Animating());
}

TEST_CASE("GlassContainer: a materialize out keeps the entry until it settles, then drops it") {
    Container c({std::nullopt, {300, 100}, 1.0});
    c.Update({MakeItem(1, {10, 20, 100, 40})}, Runtime::Transaction{});
    c.Update({}, Default());
    ContainerFrame f = c.Frame();
    REQUIRE(f.elements.size() == 1);
    CHECK(f.elements[0].leaving);
    CHECK(f.elements[0].transition == FrameElement::Transition::MaterializeOut);
    CHECK(f.elements[0].contentOpacity == 1.0);
    Run(c, 0.2);
    f = c.Frame();
    REQUIRE(f.elements.size() == 1);
    CHECK(f.elements[0].contentOpacity < 1.0);
    CHECK(f.elements[0].scaleFactor > 0.0);
    Run(c, 2.0);
    CHECK(c.Frame().elements.empty());
}

TEST_CASE("GlassContainer: identity appears and leaves at once") {
    Container c({std::nullopt, {300, 100}, 1.0});
    c.Update({}, Runtime::Transaction{});
    Item item = MakeItem(1, {10, 20, 100, 40});
    item.transition = GlassEffectTransition::Identity();
    c.Update({item}, Default());
    ContainerFrame f = c.Frame();
    REQUIRE(f.elements.size() == 1);
    CHECK(f.elements[0].transition == FrameElement::Transition::None);
    CHECK(f.elements[0].frame.width == 100.0);
    CHECK_FALSE(f.contentEffect.has_value());
    c.Update({}, Default());
    CHECK(c.Frame().elements.empty());
}

TEST_CASE("GlassContainer: GlassShapesOf gives ComposeContainer each element's glass at its frame") {
    Container c({std::nullopt, {300, 100}, 1.0});
    Item a = MakeItem(1, {10, 20, 100, 40});
    Item b = MakeItem(2, {120, 20, 44, 44});
    b.shape.cornerRadius = 10.0;
    c.Update({a, b}, Runtime::Transaction{});
    const std::vector<Components::GlassShape> shapes = GlassShapesOf(c.Frame(), {5, 6}, 2.0);
    REQUIRE(shapes.size() == 2);
    CHECK(shapes[0].x == 30.0);
    CHECK(shapes[0].y == 52.0);
    CHECK(shapes[0].scale == 2.0);
    CHECK(shapes[0].configuration.Width == 100.0);
    CHECK_FALSE(shapes[0].configuration.CornerRadius.has_value());
    CHECK(shapes[1].configuration.CornerRadius == 10.0);
    REQUIRE(shapes[0].configuration.Metrics.has_value());
    CHECK(shapes[0].configuration.Metrics->MinimumDistance == 40.0);
}
