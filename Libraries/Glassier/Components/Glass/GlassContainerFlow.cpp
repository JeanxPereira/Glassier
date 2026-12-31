#include <Glassier/Components/GlassContainer.h>

#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>

// The update's flow (Glassier-Evidence Notes\SwiftUICore\GlassResolverFlow26B131.md): the diff of two lists of stable ids
// (CollectionChanges), the stable ids (ResolvedIDs, Resolver.modelEntries), and the resolver's order (resolve, preProcess,
// updateRemoval, updateInsertion, canReuseEntry, reuseEntry, updateMatched, postProcess). Read from the disassembly and the
// pseudocode; nothing here runs under the judge (Swift dictionaries, sets and Entry values).
namespace Glassier::Components::GlassContainer {

namespace {

//@own: the index of `value` in `list` (the ids are distinct), as changedOffsets' dictionaries answer it
std::optional<std::size_t> IndexOf(std::span<const std::uint64_t> list, std::uint64_t value) {
    for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i] == value) return i;
    return std::nullopt;
}

//@own: whether `index` lies in a range of `kind` (the new side for Inserted, the old side otherwise)
bool InRange(std::span<const CollectionChange> changes, CollectionChange::Kind kind, std::size_t index) {
    for (const CollectionChange& c : changes) {
        if (c.kind != kind) continue;
        const std::size_t begin = kind == CollectionChange::Kind::Inserted ? c.toBegin : c.fromBegin;
        const std::size_t end = kind == CollectionChange::Kind::Inserted ? c.toEnd : c.fromEnd;
        if (index >= begin && index < end) return true;
    }
    return false;
}

//@own: the stable ids of a list of entries, as preProcess collects them (Entry +248)
std::vector<std::uint64_t> StableIDsOf(std::span<const Entry> entries) {
    std::vector<std::uint64_t> ids;
    for (const Entry& e : entries) ids.push_back(e.stableID);
    return ids;
}

// The resolver's state (prepare: +8 the new entries, +16 the old, +64 the new count, +72 the changes, +80 the set of sources'
// ModelIDs) and its output.
struct Resolver {
    std::vector<ResolvedEntry> entries;   // +8, as ResolvedEntry to carry each one's resolution
    std::vector<Entry> old;               // +16
    std::size_t newCount = 0;             // +64
    std::vector<CollectionChange> changes;   // +72
    std::vector<ModelID> sources;         // +80
    ResolverContext context;
    ResolvedIDs* ids = nullptr;
    std::uint32_t seed = 0;               // +40, the update's
    bool changed = false;                 // +24
    bool materialized = false;            // +25

    //@own: the new entries [0, newCount) as values, for the readers that take a span of Entry
    std::vector<Entry> NewEntries(bool all) const {
        std::vector<Entry> out;
        const std::size_t n = all ? entries.size() : newCount;
        for (std::size_t i = 0; i < n; ++i) out.push_back(entries[i].entry);
        return out;
    }

    // Insertion: the old entries are the candidates; removal: the new ones [0, newCount). Resolver +288 and the cross-fade
    // preference are not taken (D5).
    //@re D SwiftUICore Resolver.resolvedSourceResult(entry:isRemoval:)
    std::optional<SourceResult> ResolvedSourceResult(const Entry& entry, bool isRemoval) const {
        if (isRemoval) {
            const std::vector<Entry> candidates = NewEntries(false);
            return SourceElement(entry, candidates, context);
        }
        return SourceElement(entry, old, context);
    }

    //@own: the source entry a result names (the old entries for an insertion, the new for a removal)
    const Entry& SourceOf(const SourceResult& result, bool isRemoval) const {
        return isRemoval ? entries[result.index].entry : old[result.index];
    }

    //@own: whether the set at +80 holds `id`
    bool ContainsSource(const ModelID& id) const {
        for (const ModelID& s : sources)
            if (ModelIDEquals(s, id)) return true;
        return false;
    }

    // No matched configuration, or the result's kind byte (+260, seam SourceResultFlags: 0) set: false. Removal: false when the
    // source's ModelID is in +80 (containsSource) or a new entry has this entry's stable id or its current id
    // (containsSourceStableID). Insertion: false unless the source's ModelID is in +80. Then the source's own source the other way
    // must be this entry when there is one, and the source must lie in a range of the other kind (removed for an insertion,
    // inserted for a removal).
    //@re D SwiftUICore Resolver.canReuseEntry(_:sourceResult:isRemoval:)
    bool CanReuseEntry(const Entry& entry, const SourceResult& result, bool isRemoval) const {
        if (!MatchedConfig(entry)) return false;
        const Entry& source = SourceOf(result, isRemoval);
        if (isRemoval) {
            if (ContainsSource(source.id)) return false;
            const std::optional<StableID> current = ids ? ids->CurrentID(entry) : std::nullopt;
            for (const ResolvedEntry& e : entries)
                if (e.entry.stableID == entry.stableID || (current && e.entry.stableID == *current)) return false;
        } else if (!ContainsSource(source.id)) {
            return false;
        }
        const std::optional<SourceResult> back = ResolvedSourceResult(source, !isRemoval);
        if (back && SourceOf(*back, !isRemoval).stableID != entry.stableID) return false;
        return InRange(changes, isRemoval ? CollectionChange::Kind::Inserted : CollectionChange::Kind::Removed, result.index);
    }

    // The old entry `index`: its source among the new entries; none: materialize out (canMaterializeEntry, then
    // adjustMaterializedEntry, appended, +24 and +25), else gone. A source the entry can reuse: both ModelIDs into +80, +24, and
    // the entry is not kept (the insertion takes it). Otherwise canMatchEntry: adjustMatchedEntry, appended, +24; else the
    // materialize branch.
    //@re D SwiftUICore Resolver.updateRemoval(_:)
    void UpdateRemoval(std::size_t index) {
        const Entry entry = old[index];
        const std::optional<SourceResult> result = ResolvedSourceResult(entry, true);
        if (result) {
            const bool reuse = CanReuseEntry(entry, *result, true);
            if (reuse) {
                sources.push_back(entry.id);
                sources.push_back(SourceOf(*result, true).id);
                changed = true;
                return;
            }
            const std::vector<Entry> all = NewEntries(true);
            if (CanMatchEntry(entry, true, true, false, ContainsItemsInEntry(entry, false, all))) {
                ResolvedEntry kept{entry, Resolution::MatchedOut, result, ResolvedMinOffset(*result, true, changes)};
                entries.push_back(std::move(kept));
                changed = true;
                return;
            }
        }
        const std::vector<Entry> all = NewEntries(true);
        if (CanMaterializeEntry(entry, true, all)) {
            entries.push_back(ResolvedEntry{entry, Resolution::MaterializeOut, std::nullopt, std::nullopt});
            changed = true;
            materialized = true;
            return;
        }
    }

    // The new entry `index`: its source among the old entries. A source it can reuse: migrateID (the source's stable id),
    // updateMatched(source, index), reuseEntry, +24. A source otherwise, with a matched configuration (cross-fade not taken):
    // adjustMatchedEntry, +24. No source: canMaterializeEntry, then adjustMaterializedEntry, +24 and +25; else nothing.
    //@re D SwiftUICore Resolver.updateInsertion(_:)
    void UpdateInsertion(std::size_t index) {
        const Entry entry = entries[index].entry;
        const std::optional<SourceResult> result = ResolvedSourceResult(entry, false);
        if (result) {
            if (CanReuseEntry(entry, *result, false)) {
                ids->MigrateID(old[result->index], entries[index].entry, seed);
                UpdateMatched(result->index, index);
                ReuseEntry(index, *result);
                changed = true;
                return;
            }
            if (MatchedConfig(entry)) {
                entries[index].resolution = Resolution::MatchedIn;
                entries[index].source = result;
                entries[index].minOffset = ResolvedMinOffset(*result, false, changes);
                changed = true;
                return;
            }
        }
        const std::vector<Entry> all = NewEntries(true);
        if (CanMaterializeEntry(entry, false, all)) {
            entries[index].resolution = Resolution::MaterializeIn;
            changed = true;
            materialized = true;
            return;
        }
        entries[index].resolution = Resolution::Inserted;
    }

    // The kept pair (old `source`, new `target`). The item level (formChanges of the items, updateItemInsertion, an item leaving
    // matched through sourceElement, the item states, the scale pulse of an entry of two items or more, the tint mix) is seam
    // ItemChanges: the target keeps its own items and the change flag is not raised.
    //@re D SwiftUICore Resolver.updateMatched(source:target:)
    void UpdateMatched(std::size_t source, std::size_t target) {
        if (entries[target].resolution != Resolution::Reused) entries[target].resolution = Resolution::Kept;
        entries[target].source = SourceResult{source, {}};
    }

    // The entry state of the target (by its migrated id) gets the source's stable id, 0, the source's item ids and 0 at its head,
    // and the two ModelIDs leave +80; the drawn element continues.
    //@re D SwiftUICore Resolver.reuseEntry(target:sourceEntry:sourceIndex:)
    void ReuseEntry(std::size_t target, const SourceResult& result) {
        entries[target].resolution = Resolution::Reused;
        entries[target].source = SourceResult{result.index, result.geometry};
        const ModelID mine = entries[target].entry.id;
        const ModelID theirs = old[result.index].id;
        std::erase_if(sources, [&](const ModelID& s) { return ModelIDEquals(s, mine) || ModelIDEquals(s, theirs); });
    }

    // adjustTransitionState for the recorded ids (the scale pulse, seam ScalePulseConsumer), then the entries sorted: an entry not
    // materializing before one materializing, else the smaller stable id first. Entry.isMaterializing(state:) is true for an entry
    // whose display material carries the identity flag (adjustMaterializedEntry's insertion, G2); the state's material is seam
    // StateMaterial.
    //@re D SwiftUICore Resolver.postProcess()
    void PostProcess() {
        auto materializing = [](const ResolvedEntry& e) { return e.resolution == Resolution::MaterializeIn; };
        std::stable_sort(entries.begin(), entries.end(), [&](const ResolvedEntry& a, const ResolvedEntry& b) {
            const bool ma = materializing(a);
            const bool mb = materializing(b);
            if (ma != mb) return mb;
            return a.entry.stableID < b.entry.stableID;
        });
    }
};

} // namespace

// Two dictionaries map each id to its index; duplicates fall back to Swift's CollectionDifference (not ported: the stable ids of
// an update are distinct). Then the walk: the new list done, the old offset is removed; the old done, the new one inserted;
// equal ids, both advance; else, with j the old id's new index and i the new id's old index: the new id absent from the old
// list inserts it when the old id is in the new list, else removes the old one; present, it inserts when the old id is in the new
// list at or after the cursor and (i < old cursor or i - old cursor >= j - new cursor), else removes the old one.
//@re D SwiftUICore closure #1 in closure #1 in CollectionChanges.changedOffsets<A, B>(from:to:limit:)
ChangedOffsets ChangedOffsetsOf(std::span<const std::uint64_t> from, std::span<const std::uint64_t> to) {
    for (std::size_t i = 0; i < from.size(); ++i)
        if (IndexOf(from, from[i]) != i) throw std::logic_error("changedOffsets: duplicate ids take CollectionDifference");
    for (std::size_t i = 0; i < to.size(); ++i)
        if (IndexOf(to, to[i]) != i) throw std::logic_error("changedOffsets: duplicate ids take CollectionDifference");
    ChangedOffsets out;
    std::size_t o = 0, n = 0;
    while (o < from.size() || n < to.size()) {
        if (n == to.size()) {
            out.removed.push_back(o++);
            continue;
        }
        if (o == from.size()) {
            out.inserted.push_back(n++);
            continue;
        }
        if (from[o] == to[n]) {
            ++o;
            ++n;
            continue;
        }
        const std::optional<std::size_t> j = IndexOf(to, from[o]);
        const std::optional<std::size_t> i = IndexOf(from, to[n]);
        bool insert;
        if (i) {
            insert = j && *j >= n && (*i < o || *i - o >= *j - n);
        } else {
            insert = j.has_value();
        }
        if (insert) out.inserted.push_back(n++);
        else out.removed.push_back(o++);
    }
    return out;
}

// A new range at each gap between consecutive offsets.
//@re D SwiftUICore convertOffsetsToRanges #1 <A, B><A1, B1>(_:) in CollectionChanges.formChanges<A, B>(from:to:)
std::vector<std::pair<std::size_t, std::size_t>> OffsetsToRanges(std::span<const std::size_t> offsets) {
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
    for (const std::size_t offset : offsets) {
        if (!ranges.empty() && ranges.back().second == offset) ranges.back().second = offset + 1;
        else ranges.push_back({offset, offset + 1});
    }
    return ranges;
}

// At each position: every removed range that starts at the old cursor; then the inserted range that starts at the new cursor,
// else the matched run up to the next removed or inserted start (or the ends); until both cursors reach their ends.
//@re D SwiftUICore CollectionChanges.formChanges<A, B>(from:to:)
std::vector<CollectionChange> FormChanges(std::span<const std::uint64_t> from, std::span<const std::uint64_t> to) {
    const ChangedOffsets offsets = ChangedOffsetsOf(from, to);
    const auto removed = OffsetsToRanges(offsets.removed);
    const auto inserted = OffsetsToRanges(offsets.inserted);
    std::vector<CollectionChange> changes;
    std::size_t o = 0, n = 0, r = 0, k = 0;
    while (o < from.size() || n < to.size()) {
        while (r < removed.size() && removed[r].first == o) {
            changes.push_back({CollectionChange::Kind::Removed, removed[r].first, removed[r].second, 0, 0});
            o = removed[r].second;
            ++r;
        }
        if (o >= from.size() && n >= to.size()) break;
        if (k < inserted.size() && inserted[k].first == n) {
            changes.push_back({CollectionChange::Kind::Inserted, 0, 0, inserted[k].first, inserted[k].second});
            n = inserted[k].second;
            ++k;
            continue;
        }
        const std::size_t oldStop = r < removed.size() ? removed[r].first : from.size();
        const std::size_t newStop = k < inserted.size() ? inserted[k].first : to.size();
        const std::size_t run = std::min(oldStop - o, newStop - n);
        changes.push_back({CollectionChange::Kind::Matched, o, o + run, n, n + run});
        o += run;
        n += run;
    }
    return changes;
}

// The entry's ModelID key when present (its seed refreshed), else the first item whose implicit key is present.
//@re D SwiftUICore ResolvedIDs.existingID(entry:)
std::optional<StableID> ResolvedIDs::ExistingID(const Entry& entry, std::uint32_t seed) {
    for (ModelKey& key : models)
        if (ModelIDEquals(key.id, entry.id)) {
            key.seed = seed;
            return key.stable;
        }
    for (const Item& item : entry.items)
        for (ItemKey& key : items)
            if (key.implicitID == item.implicitID) {
                key.seed = seed;
                return key.stable;
            }
    return std::nullopt;
}

//@own: currentID(entry:) is read by name only (seam CurrentID): existingID's lookup without its refresh
std::optional<StableID> ResolvedIDs::CurrentID(const Entry& entry) const {
    for (const ModelKey& key : models)
        if (ModelIDEquals(key.id, entry.id)) return key.stable;
    for (const Item& item : entry.items)
        for (const ItemKey& key : items)
            if (key.implicitID == item.implicitID) return key.stable;
    return std::nullopt;
}

// The ModelID key, then each item's implicit key (case item, explicit id nil), set to the id at the update's seed.
//@re D SwiftUICore Resolver.modelEntries(storage:transaction:)
void ResolvedIDs::Store(const Entry& entry, StableID stable, std::uint32_t seed) {
    bool found = false;
    for (ModelKey& key : models)
        if (ModelIDEquals(key.id, entry.id)) {
            key.stable = stable;
            key.seed = seed;
            found = true;
        }
    if (!found) models.push_back({entry.id, stable, seed});
    for (const Item& item : entry.items) {
        bool present = false;
        for (ItemKey& key : items)
            if (key.implicitID == item.implicitID) {
                key.stable = stable;
                key.seed = seed;
                present = true;
            }
        if (!present) items.push_back({item.implicitID, stable, seed});
    }
}

// The source's existing id (existingID(entry:), which refreshes its key) leaves the dictionary under the source's ModelID and
// under each of its items' item keys; updateID(_:entry:) stores it under the entry's keys; the entry's +248 becomes the source's.
// A source without a key keeps the table as it is (that branch is not read).
//@re D SwiftUICore ResolvedIDs.migrateID(from:to:)
void ResolvedIDs::MigrateID(const Entry& source, Entry& entry, std::uint32_t seed) {
    const std::optional<StableID> existing = ExistingID(source, seed);
    if (existing) {
        std::erase_if(models, [&](const ModelKey& key) { return ModelIDEquals(key.id, source.id); });
        for (const Item& item : source.items)
            std::erase_if(items, [&](const ItemKey& key) { return key.implicitID == item.implicitID; });
        Store(entry, *existing, seed);
    }
    entry.stableID = source.stableID;
}

// Every value whose seed is not the current one is removed.
//@re D SwiftUICore SeedValues.collect()
void ResolvedIDs::Collect(std::uint32_t seed) {
    std::erase_if(models, [&](const ModelKey& key) { return key.seed != seed; });
    std::erase_if(items, [&](const ItemKey& key) { return key.seed != seed; });
}

// +40 is the update's seed, +48 the set of ids taken this update. Per entry: existingID; found and not yet taken, it is taken;
// otherwise +56 is post-incremented and the entry's keys store it. The id is the entry's +248.
//@re D SwiftUICore Resolver.modelEntries(storage:transaction:)
void AssignStableIDs(std::vector<Entry>& entries, ResolvedIDs& ids, StableID& next, std::uint32_t seed) {
    std::vector<StableID> used;
    for (Entry& entry : entries) {
        const std::optional<StableID> existing = ids.ExistingID(entry, seed);
        if (existing && std::find(used.begin(), used.end(), *existing) == used.end()) {
            used.push_back(*existing);
            entry.stableID = *existing;
            continue;
        }
        const StableID id = next++;
        ids.Store(entry, id, seed);
        entry.stableID = id;
    }
}

// Both lists empty: nothing. Otherwise preProcess (formChanges of the old and new stable ids into +72; preProcessEntry of each
// matched pair copies the new items' properties, which Glassier's items carry as fields), updateRemoval of every removed offset,
// updateInsertion of every inserted offset, updateMatched of every matched pair, postProcess.
//@re D SwiftUICore Resolver.resolve()
ResolverOutput Resolve(std::span<const Entry> oldEntries, std::vector<Entry> newEntries, const ResolverContext& context,
                       ResolvedIDs& ids, std::uint32_t seed) {
    Resolver r;
    r.old.assign(oldEntries.begin(), oldEntries.end());
    for (Entry& e : newEntries) r.entries.push_back(ResolvedEntry{std::move(e), Resolution::Kept, std::nullopt, std::nullopt});
    r.newCount = r.entries.size();
    r.context = context;
    r.ids = &ids;
    r.seed = seed;
    ResolverOutput out;
    if (r.old.empty() && r.entries.empty()) return out;

    r.changes = FormChanges(StableIDsOf(r.old), StableIDsOf(r.NewEntries(false)));
    const std::vector<CollectionChange> changes = r.changes;
    for (const CollectionChange& c : changes)
        if (c.kind == CollectionChange::Kind::Removed)
            for (std::size_t i = c.fromBegin; i < c.fromEnd; ++i) r.UpdateRemoval(i);
    for (const CollectionChange& c : changes)
        if (c.kind == CollectionChange::Kind::Inserted)
            for (std::size_t i = c.toBegin; i < c.toEnd; ++i) r.UpdateInsertion(i);
    for (const CollectionChange& c : changes)
        if (c.kind == CollectionChange::Kind::Matched)
            for (std::size_t i = 0; i < c.fromEnd - c.fromBegin; ++i) r.UpdateMatched(c.fromBegin + i, c.toBegin + i);
    r.PostProcess();

    out.entries = std::move(r.entries);
    out.changed = r.changed;
    out.materialized = r.materialized;
    out.changes = std::move(r.changes);
    return out;
}

} // namespace Glassier::Components::GlassContainer
