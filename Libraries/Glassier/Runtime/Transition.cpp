#include <Glassier/Runtime/Transition.h>

#include <cmath>

namespace Glassier::Runtime {

// willAppear -1, identity 0, didDisappear 1 (the table at 0x1913fcd38).
//@re D SwiftUICore TransitionPhase.value.getter
double TransitionPhaseValue(TransitionPhase phase) {
    switch (phase) {
    case TransitionPhase::WillAppear: return -1.0;
    case TransitionPhase::Identity: return 0.0;
    case TransitionPhase::DidDisappear: return 1.0;
    }
    return 0.0;
}

//@re D SwiftUICore TransitionPhase.isIdentity.getter
bool IsIdentity(TransitionPhase phase) {
    return phase == TransitionPhase::Identity;
}

//@own: a fade, a clip and a scale are whole, a place is no distance away
std::array<double, 2> Transition::At(Effect effect) {
    switch (effect) {
    case Effect::Opacity:
    case Effect::Reveal: return {1.0, 0.0};
    case Effect::Scale: return {1.0, 1.0};
    case Effect::Offset:
    case Effect::Blur:
    case Effect::Move: break;
    }
    return {0.0, 0.0};
}

//@re D SwiftUICore OpacityTransition.body(content:phase:)
Transition Transition::Opacity() {
    Transition out;
    out.parts_ = {{Effect::Opacity, {0.0, 0.0}, {0.0, 0.0}}};
    return out;
}
//@re D SwiftUICore IdentityTransition.body(content:phase:)
Transition Transition::Identity() { return {}; }
//@re D SwiftUICore OffsetTransition.body(content:phase:)
Transition Transition::Offset(double x, double y) {
    Transition out;
    out.parts_ = {{Effect::Offset, {x, y}, {x, y}}};
    return out;
}

namespace {

//@re D SwiftUICore MoveTransition.MoveLayout.placement
std::array<double, 2> Beyond(Edge edge) {
    switch (edge) {
    case Edge::Top: return {0.0, -1.0};
    case Edge::Leading: return {-1.0, 0.0};
    case Edge::Bottom: return {0.0, 1.0};
    case Edge::Trailing: return {1.0, 0.0};
    }
    return {0.0, 0.0};
}

//@own: a move in from one side and out by another
Transition::Part Across(std::array<double, 2> from, std::array<double, 2> to) { return {Transition::Effect::Move, from, to}; }

} // namespace

//@re D SwiftUICore MoveTransition.body(content:phase:)
Transition Transition::Move(Edge edge) {
    Transition out;
    out.parts_ = {Across(Beyond(edge), Beyond(edge))};
    return out;
}
//@re D SwiftUICore SlideTransition.body(content:phase:)
Transition Transition::Slide() {
    Transition out;
    out.parts_ = {Across(Beyond(Edge::Leading), Beyond(Edge::Trailing))};
    return out;
}
//@re D SwiftUICore PushTransition.body(content:phase:)
Transition Transition::Push(Edge from) {
    const std::array<double, 2> in = Beyond(from);
    Transition out = Opacity();
    out.parts_.push_back(Across(in, {-in[0], -in[1]}));
    return out;
}
//@re D SwiftUICore ScaleTransition.body(content:phase:)
Transition Transition::Scale(double scale, UnitPoint anchor) {
    Transition out;
    out.parts_ = {{Effect::Scale, {scale, scale}, {scale, scale}, anchor}};
    return out;
}
//@re D SwiftUICore BlurReplaceTransition.body(content:phase:)
Transition Transition::BlurReplace(bool up) {
    const double gone = up ? 1.1 : 0.9;
    Transition out = Opacity();
    out.parts_.push_back({Effect::Blur, {7.0, 0.0}, {7.0, 0.0}});
    out.parts_.push_back({Effect::Scale, {0.9, 0.9}, {gone, gone}, UnitPoint{0.5, 0.5}});
    return out;
}
//@re D SwiftUI VerticalDisclosureTransition.body(content:phase:)
Transition Transition::VerticalDisclosure() {
    Transition out;
    out.parts_ = {{Effect::Reveal, {0.0, 0.0}, {0.0, 0.0}}};
    return out;
}

// Both apply, one in the other: the insertion is the identity as the view goes, the removal as it comes.
//@re D SwiftUICore AsymmetricTransition.body(content:phase:)
Transition Transition::Asymmetric(const Transition& insertion, const Transition& removal) {
    Transition out;
    for (Part part : insertion.parts_) part.disappearing = At(part.effect), out.parts_.push_back(part);
    for (Part part : removal.parts_) part.appearing = At(part.effect), out.parts_.push_back(part);
    return out;
}

//@re D SwiftUICore CombiningTransition.body(content:phase:)
Transition Transition::Combined(const Transition& with) const {
    Transition out = *this;
    out.parts_.insert(out.parts_.end(), with.parts_.begin(), with.parts_.end());
    return out;
}

//@re D SwiftUICore AnyTransition.animation(_:)
Transition Transition::Animated(const Animation& animation) const {
    Transition out = *this;
    for (Part& part : out.parts_) part.animation = animation;
    return out;
}

// Words 0, 0, tag 0x41.
//@re D SwiftUICore static GlassEffectTransition.matchedGeometry.getter
GlassEffectTransition GlassEffectTransition::MatchedGeometry() {
    return {0, 0, 0x41};
}

// Word 0 the content effect (.automatic 0, .disabled 1), word 1 0, tag 0x00.
//@re D SwiftUICore static _GlassEffectTransition.materialize(contentEffect:)
GlassEffectTransition GlassEffectTransition::Materialize(GlassContentEffect contentEffect) {
    return {static_cast<std::uint64_t>(contentEffect), 0, 0x00};
}

// Words 0, 0, tag 0x80.
//@re D SwiftUICore static GlassEffectTransition.identity.getter
GlassEffectTransition GlassEffectTransition::Identity() {
    return {0, 0, 0x80};
}

//@own: an item with no tag modifier above it has no explicit id, no union and a nil transition, as an Item without the keys
GlassItemTags GlassItemTagsKey::DefaultValue() {
    return {};
}

// t = (sqrt(x^2 + y^2) / sqrt(w^2 + h^2)) * scale; base + (limit < t ? limit : t) (FCSEL .. MI: a NaN t passes).
//@re D SwiftUICore Resolver.adjustMatchedEntry
double GlassMatchedEntryStartDelay(Point minOffset, Size containerSize, const GlassContainerTransitionSettings& settings) {
    const double offset = std::sqrt(minOffset.x * minOffset.x + minOffset.y * minOffset.y);
    const double diagonal = std::sqrt(containerSize.width * containerSize.width + containerSize.height * containerSize.height);
    const double t = (offset / diagonal) * settings.delayScale;
    return settings.delayBase + (settings.delayLimit < t ? settings.delayLimit : t);
}

} // namespace Glassier::Runtime
