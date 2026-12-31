#pragma once

#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What the Runtime carries of a view's transition and of the glass container's tags (M4 Stage 3).
//
// TransitionPhase as SwiftUI encodes it (Notes\SwiftUICore\GlassMaterialize26B131.md): 0 willAppear, 1 identity, 2 didDisappear,
// with the values -1, 0, 1 (the table at 0x1913fcd38). A node inserted under an animated transaction is reported willAppear, then
// identity, and its phase value moves from -1 to 0 on the transaction's animation; a node removed under one is reported
// didDisappear, kept, and its phase value moves from 0 to 1; it is dropped when that settles. With no animation an insertion is at
// identity at once and a removal is dropped at once. That the phase value is what decides when a removed view goes is Glassier's
// (SwiftUI's completion of a removal transition is not read: seam RemovalCompletion); a consumer of the phases (the glass
// container, Stage 4) animates its own values with the same transaction.
//
// The glass tags (GlassUnion26B131.md, GlassMatching26B131.md, GlassMaterialize26B131.md): glassEffectID(_:in:) gives an item its
// explicit id and namespace, glassEffectUnion(id:namespace:) its union id and namespace (GroupIDKey, GroupNamespaceKey),
// glassEffectTransition(_:) its TransitionKey. They tag the items below them and draw nothing. An id is a string here, where
// SwiftUI takes any Hashable.
namespace Glassier::Runtime {

enum class TransitionPhase : std::uint8_t { WillAppear = 0, Identity = 1, DidDisappear = 2 };

double TransitionPhaseValue(TransitionPhase phase);
bool IsIdentity(TransitionPhase phase);

// AnyTransition, for a view's .Transition(_:): what a view is drawn with as it comes (willAppear) and as it goes (didDisappear), each part moving to or
// from the identity on the animation of the change that brought or took the view, or on its own. Notes\SwiftUICore\Transitions26B131.md.
//
//   .Transition(Transition::Move(Edge::Bottom).Combined(Transition::Opacity()))
class Transition {
public:
    enum class Effect : std::uint8_t {
        Opacity,   // the first number
        Offset,    // points, along the reading direction and down
        Move,      // parts of the view's own size
        Scale,     // across and down, about the anchor
        Reveal,    // the part of the height that shows, from the top
        Blur       // the radius, the first number
    };
    struct Part {
        Effect effect;
        std::array<double, 2> appearing, disappearing;
        UnitPoint anchor = {};
        std::optional<Animation> animation = {};
        bool operator==(const Part& other) const { return effect == other.effect && appearing == other.appearing && disappearing == other.disappearing; }
    };

    // The default of a view that names none.
    static Transition Opacity();
    // Comes and goes at once.
    static Transition Identity();
    static Transition Offset(double x, double y);
    static Transition Move(Edge edge);
    // In from the leading edge, out by the trailing one.
    static Transition Slide();
    // In from the edge and out by the opposite one, with a fade.
    static Transition Push(Edge from);
    static Transition Scale(double scale = 0.00001, UnitPoint anchor = {});
    // blurReplace(_:): out of focus, a tenth smaller and clear, for one text or symbol in the place of another. Up, what goes away grows instead.
    static Transition BlurReplace(bool up = false);
    static Transition Asymmetric(const Transition& insertion, const Transition& removal);
    // Opened from its top edge down, as a DisclosureGroup's content.
    static Transition VerticalDisclosure();

    Transition Combined(const Transition& with) const;
    // animation(_:): in place of the change's own, also where that has none.
    Transition Animated(const Animation& animation) const;

    const std::vector<Part>& Parts() const { return parts_; }
    // An effect's numbers where the view simply is.
    static std::array<double, 2> At(Effect effect);
    bool operator==(const Transition&) const = default;

private:
    std::vector<Part> parts_;   // the innermost first
};

// The trait .Transition(_:) sets.
struct TransitionKey {
    using Value = Transition;
};

// Namespace.ID: one per Namespace property of a view, stable while the view's node lives. How SwiftUI draws the value is not
// read (seam NamespaceIDSource); Glassier counts.
struct NamespaceID {
    std::uint64_t value = 0;
    bool operator==(const NamespaceID&) const = default;
};

// An id in a namespace: glassEffectID's and glassEffectUnion's.
struct GlassEffectIdentity {
    std::string id;
    NamespaceID ns;
    bool operator==(const GlassEffectIdentity&) const = default;
};

// _GlassEffectTransition.ContentEffect of materialize(contentEffect:): .automatic 0, .disabled 1.
enum class GlassContentEffect : std::uint64_t { Automatic = 0, Disabled = 1 };

// _GlassEffectTransition: two words and a tag byte at +0x10. A nil transition is std::nullopt (tag 0xFE and above in SwiftUI).
// matchedGeometry(groupID:) and matchedGeometry(properties:anchor:) fill the configuration's words; their layout is seam
// MatchedConfigLayout, so only the plain .matchedGeometry is built.
struct GlassEffectTransition {
    std::uint64_t word0 = 0;
    std::uint64_t word1 = 0;
    std::uint8_t tag = 0;

    static GlassEffectTransition MatchedGeometry();
    static GlassEffectTransition Materialize(GlassContentEffect contentEffect = GlassContentEffect::Automatic);
    static GlassEffectTransition Identity();

    bool operator==(const GlassEffectTransition&) const = default;
};

// The tags an item has from the modifiers above it.
struct GlassItemTags {
    std::optional<GlassEffectIdentity> id;
    std::optional<GlassEffectIdentity> unionId;
    std::optional<GlassEffectTransition> transition;
    bool operator==(const GlassItemTags&) const = default;
};

// The environment key the tags descend through.
struct GlassItemTagsKey {
    using Value = GlassItemTags;
    static Value DefaultValue();
};

// What the Graph reports of a transition: a node's phase, with the transaction of the update that changed it, and when a removed
// node is dropped.
struct TransitionEvent {
    enum class Kind { Phase, Dropped };
    Kind kind = Kind::Phase;
    std::uint64_t node = 0;
    TransitionPhase phase = TransitionPhase::Identity;
    Transaction transaction;
    GlassItemTags glass;
};

// A matched entry's start delay (adjustMatchedEntry, 0x1905466d8..0x190546708): base + min(limit, |minOffset| / |container size|
// * scale), the settings' (0.1, 0.2, 0.4 by default). The minimum offset is the resolver's (resolvedMinOffset, Stage 4). The
// container asks for it when the transaction's animation is Animation.default or useDefaultGlassContainerAnimation is set, and
// Reduce Motion is off (D5).
double GlassMatchedEntryStartDelay(Point minOffset, Size containerSize, const GlassContainerTransitionSettings& settings);

} // namespace Glassier::Runtime
