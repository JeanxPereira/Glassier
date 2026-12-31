#include <Glassier/Components/GlassContainer.h>

#include <bit>
#include <cmath>
#include <limits>

// The container's items and entries (Glassier-Evidence Notes\SwiftUICore\GlassUnion26B131.md) and the CoreGraphics leaves its
// functions call (read from the disassembly of 26B131's CoreGraphics; CGRectUnion and CGRectEqualToRect judged).
namespace Glassier::Components::GlassContainer {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

//@re D CoreGraphics CGRectUnion
double MinNM(double a, double b) {
    // FMINNM: a NaN operand gives the other; -0 is below +0.
    if (std::isnan(a)) return b;
    if (std::isnan(b)) return a;
    if (a == b) return std::signbit(a) ? a : b;
    return a < b ? a : b;
}

//@re D CoreGraphics CGRectUnion
double MaxNM(double a, double b) {
    if (std::isnan(a)) return b;
    if (std::isnan(b)) return a;
    if (a == b) return std::signbit(a) ? b : a;
    return a > b ? a : b;
}

//@own: the two explicit ids (and their namespaces) of Item.ID == and ModelID.matches: both nil, or both set and equal
bool SameExplicit(const std::optional<Runtime::GlassEffectIdentity>& a, const std::optional<Runtime::GlassEffectIdentity>& b) {
    if (!a && !b) return true;
    return a && b && *a == *b;
}

// _Glass.Variant.ID ==, isEnabled, then the group id and its namespace (an AnyHashable2 box compared by isEqual: here the string).
//@re D SwiftUICore static GlassContainer.Entry.GroupID.==
bool GroupIDEqual(const ModelID& a, const ModelID& b) {
    return a.variant == b.variant && a.isEnabled == b.isEnabled && a.group == b.group;
}

// Equal implicit identities, and both explicit ids nil or both set, equal and in one namespace.
//@re D SwiftUICore static GlassContainer.Item.ID.==
bool ItemIDEqual(const ModelID& a, const ModelID& b) {
    return a.implicitID == b.implicitID && SameExplicit(a.explicitID, b.explicitID);
}

//@own: the first explicit id of an entry's items, which Entry.matches compares pair by pair
const std::optional<Runtime::GlassEffectIdentity>& ExplicitOf(const Item& item) {
    return item.explicitID;
}

} // namespace

// (+inf, +inf, 0, 0).
//@re D CoreGraphics CGRectNull
Rect RectNull() {
    return {kInfinity, kInfinity, 0.0, 0.0};
}

// x or y equal to +inf (FCMEQ with 0x7FF0000000000000, ORed).
//@re D CoreGraphics CGRectIsNull
bool RectIsNull(Rect r) {
    return r.x == kInfinity || r.y == kInfinity;
}

// x + fminnm(w, 0).
//@re D CoreGraphics CGRectGetMinX
double RectGetMinX(Rect r) {
    return r.x + MinNM(r.width, 0.0);
}

// |w| + (x + fminnm(w, 0)).
//@re D CoreGraphics CGRectGetMaxX
double RectGetMaxX(Rect r) {
    return std::fabs(r.width) + (r.x + MinNM(r.width, 0.0));
}

//@re D CoreGraphics CGRectGetMinY
double RectGetMinY(Rect r) {
    return r.y + MinNM(r.height, 0.0);
}

//@re D CoreGraphics CGRectGetMaxY
double RectGetMaxY(Rect r) {
    return std::fabs(r.height) + (r.y + MinNM(r.height, 0.0));
}

//@re D CoreGraphics CGRectGetWidth
double RectGetWidth(Rect r) {
    return std::fabs(r.width);
}

//@re D CoreGraphics CGRectGetHeight
double RectGetHeight(Rect r) {
    return std::fabs(r.height);
}

// A null rectangle on either side gives the other as it is; else both are standardized (origin + fminnm(size, 0), far edge
// |size| + origin) and the union is fminnm of the origins and fmaxnm of the far edges.
//@re D CoreGraphics CGRectUnion
Rect RectUnion(Rect a, Rect b) {
    if (RectIsNull(a)) return b;
    if (RectIsNull(b)) return a;
    const double ax = a.x + MinNM(a.width, 0.0), ay = a.y + MinNM(a.height, 0.0);
    const double bx = b.x + MinNM(b.width, 0.0), by = b.y + MinNM(b.height, 0.0);
    const double aw = std::fabs(a.width) + ax, ah = std::fabs(a.height) + ay;
    const double bw = std::fabs(b.width) + bx, bh = std::fabs(b.height) + by;
    const double x = MinNM(ax, bx), y = MinNM(ay, by);
    const double right = MaxNM(aw, bw), bottom = MaxNM(ah, bh);
    return {x, y, right - x, bottom - y};
}

// Either null: null. Else the standardized origins' fmaxnm and far edges' fminnm; a negative (or NaN) side gives null.
//@re D CoreGraphics CGRectIntersection
Rect RectIntersection(Rect a, Rect b) {
    if (RectIsNull(a) || RectIsNull(b)) return RectNull();
    const double ax = a.x + MinNM(a.width, 0.0), ay = a.y + MinNM(a.height, 0.0);
    const double bx = b.x + MinNM(b.width, 0.0), by = b.y + MinNM(b.height, 0.0);
    const double ar = std::fabs(a.width) + ax, ab = std::fabs(a.height) + ay;
    const double br = std::fabs(b.width) + bx, bb = std::fabs(b.height) + by;
    const double x = MaxNM(ax, bx), y = MaxNM(ay, by);
    const double w = MinNM(ar, br) - x, h = MinNM(ab, bb) - y;
    if (!(w >= 0.0) || !(h >= 0.0)) return RectNull();
    return {x, y, w, h};
}

// Both null: true; one null: false; else the standardized origins and the sizes' magnitudes equal.
//@re D CoreGraphics CGRectEqualToRect
bool RectEqualToRect(Rect a, Rect b) {
    const bool nullA = RectIsNull(a), nullB = RectIsNull(b);
    if (nullA || nullB) return nullA && nullB;
    return a.x + MinNM(a.width, 0.0) == b.x + MinNM(b.width, 0.0) && a.y + MinNM(a.height, 0.0) == b.y + MinNM(b.height, 0.0) &&
           std::fabs(a.width) == std::fabs(b.width) && std::fabs(a.height) == std::fabs(b.height);
}

//@own: Glassier's _Glass.Variant.ID: the role and variant property list are the recipe's variant here, beside the two flags words
VariantID VariantIDOf(const Glass& glass) {
    return {glass.configuration.Variant, glass.setOptions, glass.clearedOptions};
}

// Flag 0x20000 set in +0x48 and cleared in +0x50. Option 1's rewrite from its own payload is not carried (Glassier's glass has no
// option 1).
//@re D SwiftUICore _Glass.identity()
Glass IdentityGlass(const Glass& glass) {
    Glass out = glass;
    out.setOptions |= kIdentityOption;
    out.clearedOptions &= ~kIdentityOption;
    return out;
}

// G1 = _Glass.identity() inlined, option 5 a box of UInt32 0 (not carried), then flag 0x2000000 set in +0x48 and cleared in +0x50.
//@re D SwiftUICore Resolver.adjustMaterializedEntry(_:isRemoval:)
Glass MaterializeStartGlass(const Glass& glass) {
    Glass out = IdentityGlass(glass);
    out.setOptions |= kForceColorResolutionOption;
    out.clearedOptions &= ~kForceColorResolutionOption;
    return out;
}

// A union id with its namespace: case group (the glass's variant id, isEnabled, the id, the namespace); otherwise case item.
//@re D SwiftUICore GlassContainer.Item.entryID.getter
ModelID EntryIDOf(const Item& item) {
    ModelID id;
    if (item.unionID) {
        id.kind = ModelID::Case::Group;
        id.variant = VariantIDOf(item.glass);
        id.isEnabled = item.isEnabled;
        id.group = *item.unionID;
        return id;
    }
    id.kind = ModelID::Case::Item;
    id.implicitID = item.implicitID;
    id.explicitID = item.explicitID;
    return id;
}

// Group against group by GroupID ==; item against item by the explicit ids when both have one, else the implicit identities;
// invalid only against invalid.
//@re D SwiftUICore GlassContainer.Entry.ModelID.matches(_:)
bool ModelIDMatches(const ModelID& a, const ModelID& b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case ModelID::Case::Group: return GroupIDEqual(a, b);
    case ModelID::Case::Item:
        if (a.explicitID && b.explicitID) return *a.explicitID == *b.explicitID;
        return a.implicitID == b.implicitID;
    case ModelID::Case::Invalid: return true;
    }
    return false;
}

// Group against group by GroupID ==, item against item by Item.ID == (an explicit id against none differs), invalid only against
// invalid (word 5 0x8000000000000000 and the other words 0), any other pair false.
//@re D SwiftUICore static GlassContainer.Entry.ModelID.==
bool ModelIDEquals(const ModelID& a, const ModelID& b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case ModelID::Case::Group: return GroupIDEqual(a, b);
    case ModelID::Case::Item: return ItemIDEqual(a, b);
    case ModelID::Case::Invalid: return true;
    }
    return false;
}

// The first entry that takes the item: with a union id only a group entry of an equal GroupID, otherwise only an item entry of an
// equal Item.ID. The item is appended and the entry's isHidden ORs the item's HiddenKey.
//@re D SwiftUICore GlassContainer.Storage.appendToExistingEntry(item:)
bool AppendToExistingEntry(Storage& storage, const Item& item) {
    const ModelID mine = EntryIDOf(item);
    for (Entry& entry : storage.entries) {
        if (entry.id.kind != mine.kind) continue;
        const bool takes = mine.kind == ModelID::Case::Group ? GroupIDEqual(entry.id, mine) : ItemIDEqual(entry.id, mine);
        if (!takes) continue;
        entry.items.push_back(item);
        entry.isHidden = entry.isHidden || item.hidden;
        return true;
    }
    return false;
}

// An entry of the item: its ModelID, glass and shape, items = [item], isEnabled, isHidden from HiddenKey, state seed 0. The stable
// id (the shape box's vtable +128) gives way to Resolver.modelEntries' (GlassResolverFlow26B131.md). The transform's affine
// part and the display material's z index and backdrop keys are not carried (Glassier's items have none).
//@re D SwiftUICore GlassContainer.Storage.appendToNewEntry(item:)
void AppendToNewEntry(Storage& storage, const Item& item) {
    Entry entry;
    entry.id = EntryIDOf(item);
    entry.glass = item.glass;
    entry.shape = item.shape;
    entry.items.push_back(item);
    entry.isEnabled = item.isEnabled;
    entry.isHidden = item.hidden;
    entry.stateSeed = 0;
    storage.entries.push_back(std::move(entry));
}

// The hidden items' union ids form a set; an item of that set is marked hidden and its seed rises by 1; then each item joins an
// entry or starts one.
//@re D SwiftUICore UpdatedContainerStorage.value.getter
Storage UpdatedStorage(std::vector<Item> items, std::optional<double> smoothness) {
    Storage storage;
    storage.smoothness = smoothness;
    std::vector<Runtime::GlassEffectIdentity> hiddenGroups;
    for (const Item& item : items)
        if (item.hidden && item.unionID) hiddenGroups.push_back(*item.unionID);
    for (Item& item : items) {
        if (item.unionID) {
            bool inHidden = false;
            for (const Runtime::GlassEffectIdentity& g : hiddenGroups)
                if (g.id == item.unionID->id) inHidden = true;
            if (inHidden) {
                item.hidden = true;
                item.seed += 1;
            }
        }
        if (!AppendToExistingEntry(storage, item)) AppendToNewEntry(storage, item);
    }
    return storage;
}

// _Glass.ID == of the glasses (here their variant ids and tints: seam GlassID), ModelID.matches, the same item count, and pair
// by pair the explicit id when both have one, else the implicit identities.
//@re D SwiftUICore GlassContainer.Entry.matches(_:)
bool EntryMatches(const Entry& a, const Entry& b) {
    if (!(VariantIDOf(a.glass) == VariantIDOf(b.glass))) return false;
    if (a.glass.configuration.Tint.has_value() != b.glass.configuration.Tint.has_value()) return false;
    if (!ModelIDMatches(a.id, b.id)) return false;
    if (a.items.size() != b.items.size()) return false;
    for (std::size_t i = 0; i < a.items.size(); ++i) {
        const auto& ea = ExplicitOf(a.items[i]);
        const auto& eb = ExplicitOf(b.items[i]);
        if (ea && eb) {
            if (!(*ea == *eb)) return false;
        } else if (a.items[i].implicitID != b.items[i].implicitID) {
            return false;
        }
    }
    return true;
}

//@re D SwiftUICore GlassContainer.Storage.matches(_:)
bool StorageMatches(const Storage& a, const Storage& b) {
    if (a.entries.size() != b.entries.size()) return false;
    for (std::size_t i = 0; i < a.entries.size(); ++i)
        if (!EntryMatches(a.entries[i], b.entries[i])) return false;
    return true;
}

// r = null; per anchor: skip a null one and one with a NaN; r = r equal to null ? a : CGRectUnion(r, a).
//@re D SwiftUICore GlassContainer.Entry.unionBounds(itemAnchors:transform:)
Rect UnionBounds(std::span<const Rect> anchors) {
    Rect r = RectNull();
    for (const Rect& a : anchors) {
        if (RectIsNull(a)) continue;
        if (std::isnan(a.x) || std::isnan(a.y) || std::isnan(a.width) || std::isnan(a.height)) continue;
        r = RectEqualToRect(r, RectNull()) ? a : RectUnion(r, a);
    }
    return r;
}

// Options 0: unionBounds of the items' anchors (ShapeBoundsSelection: every item); both rectangles null: nil.
//@re D SwiftUICore GlassContainer.Entry.shapeBounds(data:transform:cache:options:)
std::optional<Rect> ShapeBounds(const Entry& entry) {
    std::vector<Rect> anchors;
    for (const Item& item : entry.items) anchors.push_back(item.frame);
    const Rect r = UnionBounds(anchors);
    if (RectIsNull(r)) return std::nullopt;
    return r;
}

//@re D SwiftUICore GlassContainer.Entry.matchedConfig.getter
std::optional<double> MatchedGeometryConfiguration::MaxDistance() const {
    if (tag == 1) return std::nullopt;
    return maxDistance;
}

// Per item in order: no TransitionKey gives (0, 0, 1); a .matchedGeometry kind (tag & 0xC0 == 0x40) gives its words with
// tag & 0x3F; any other transition is skipped. No item, or none taken: nil ((1, 0, 0), the bytes at 0x191381630).
//@re D SwiftUICore GlassContainer.Entry.matchedConfig.getter
std::optional<MatchedGeometryConfiguration> MatchedConfig(const Entry& entry) {
    for (const Item& item : entry.items) {
        if (!item.transition) return MatchedGeometryConfiguration{0, 0.0, 1};
        const Runtime::GlassEffectTransition& t = *item.transition;
        if ((t.tag & 0xC0) == 0x40)
            return MatchedGeometryConfiguration{t.word0, std::bit_cast<double>(t.word1), static_cast<std::uint8_t>(t.tag & 0x3F)};
    }
    return std::nullopt;
}

// Per item in order: no TransitionKey gives .matchedGeometry (0, 0, 0x41); a key holding a transition gives it; no item: nil.
//@re D SwiftUICore GlassContainer.Entry.transition.getter
std::optional<Runtime::GlassEffectTransition> EntryTransition(const Entry& entry) {
    for (const Item& item : entry.items) {
        if (!item.transition) return Runtime::GlassEffectTransition::MatchedGeometry();
        return *item.transition;
    }
    return std::nullopt;
}

} // namespace Glassier::Components::GlassContainer
