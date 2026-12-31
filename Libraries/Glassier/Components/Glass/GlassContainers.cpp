#include "GlassContainers.h"

#include <Glassier/Components/ButtonBorderShape.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a glass as its container compares it: its size, its metrics and its tints are the container's to say
Material::Recipe::GlassConfiguration Alone(Material::Recipe::GlassConfiguration configuration) {
    configuration.Width = configuration.Height = 0.0;
    configuration.Metrics.reset(), configuration.Tints.clear();
    return configuration;
}

//@own: a button's drawing
const GlassButtonDrawing& DrawingOf(const Runtime::DrawItem& item) { return *static_cast<const GlassButtonDrawing*>(item.payload.get()); }

//@own: the part of a view's own fade it is drawn at
double Faded(const Runtime::DrawItem& item) { return std::clamp(1.0 - std::abs(item.phaseValue), 0.0, 1.0); }

} // namespace

//@own: the same glass in the same place
bool GlassContainers::Given::operator==(const Given& other) const {
    return node == other.node && frame.x == other.frame.x && frame.y == other.frame.y && frame.width == other.frame.width && frame.height == other.frame.height && tags == other.tags &&
           SameGlassConfiguration(configuration, other.configuration);
}

// The transaction is the newest one of an animation among the views that changed; a change without one is made at once.
//@own: the container given its glasses when one of them changed
void GlassContainers::Give(Kept& kept, const GlassButtonScene& scene, const GlassButtonGroup& group, Runtime::DrawSpan buttons) {
    std::vector<Given> given;
    std::shared_ptr<const Runtime::Transaction> change;
    std::map<std::uint64_t, std::shared_ptr<const Runtime::Transaction>> changes;
    for (std::size_t i = 0; i < group.shapes.size(); ++i) {
        const Runtime::DrawItem& item = buttons[group.buttons[i]];
        const auto before = kept.changes.find(item.node);
        if (item.change && (before == kept.changes.end() || before->second != item.change)) change = item.change;
        changes[item.node] = item.change, kept.cuts[item.node] = group.shapes[i].container;
        if (item.leaving) continue;
        const GlassButtonHit& hit = scene.hits[group.buttons[i]];
        const Rect frame = BorderShapeFrame(hit.shape, {item.settledAt.x, item.settledAt.y, item.settled.width, item.settled.height});
        given.push_back({item.node, frame, Alone(group.shapes[i].configuration), item.glass});
        // A capsule's ends are half of what its height is on the way.
        if (hit.shape != BorderShape::RoundedRectangle) given.back().configuration.CornerRadius.reset();
    }
    kept.changes = std::move(changes);
    const bool first = !kept.container;
    if (first) {
        // A matched glass that waits for its turn is run by the leaf's own time.
        kept.container = std::make_unique<GlassContainer::Container>(GlassContainer::ContainerSettings{group.spacing, {}, 1.0}, [due = kept.due, now = kept.now](double delay, std::function<void()> action) {
            due->push_back({*now + delay, std::move(action)});
            return static_cast<std::uint64_t>(due->size());
        });
    } else if (!change && given.size() == kept.given.size() && !given.empty()) {
        const Point by{given.front().frame.x - kept.given.front().frame.x, given.front().frame.y - kept.given.front().frame.y};
        std::vector<Given> moved = kept.given;
        for (Given& one : moved) one.frame.x += by.x, one.frame.y += by.y;
        const bool alike = std::ranges::equal(given, moved, [](const Given& a, const Given& b) {
            return std::abs(a.frame.x - b.frame.x) < 1e-6 && std::abs(a.frame.y - b.frame.y) < 1e-6 && Given{b.node, a.frame, b.configuration, b.tags} == a;
        });
        if (alike) {
            kept.shift.x += by.x, kept.shift.y += by.y;
            kept.given = std::move(given);
            return;
        }
    } else if (given == kept.given) {
        return;
    }
    std::vector<GlassContainer::Item> items;
    for (const Given& one : given) {
        GlassContainer::Item item;
        item.implicitID = one.node, item.explicitID = one.tags.id, item.unionID = one.tags.unionId, item.transition = one.tags.transition;
        item.glass.configuration = one.configuration;
        item.shape = {one.configuration.CornerRadius, one.configuration.CornerCurve};
        item.frame = {one.frame.x - kept.shift.x, one.frame.y - kept.shift.y, one.frame.width, one.frame.height};
        items.push_back(std::move(item));
    }
    // The room the glasses take, for the container's own, which no leaf has.
    Rect room = items.empty() ? Rect{} : items.front().frame;
    for (const GlassContainer::Item& item : items) room = GlassContainer::RectUnion(room, item.frame);
    kept.container->SetRoom(room);
    kept.container->Update(std::move(items), change && !first ? *change : Runtime::Transaction{});
    kept.given = std::move(given);
}

//@own: a group as its container draws it, and what is on its glasses
void GlassContainers::Replace(Kept& kept, const GlassButtonScene& scene, std::size_t g, Runtime::DrawSpan buttons, Point origin, double scale, std::vector<GlassButtonGroup>& groups,
                              std::vector<GlassButtonGlow>& glows) {
    using Element = GlassContainer::FrameElement;
    const GlassButtonGroup& group = scene.groups[g];
    const GlassContainer::ContainerFrame frame = kept.container->Frame();
    const Point at{origin.x + kept.shift.x, origin.y + kept.shift.y};
    std::map<std::uint64_t, std::size_t> places;   // by node, where its glass is in the group
    for (std::size_t i = 0; i < group.buttons.size(); ++i) places[buttons[group.buttons[i]].node] = i;
    for (const GlassContainerStep& step : GlassContainerPlanOf(frame, at, scale, group.spacing).steps) {
        GlassButtonGroup made;
        made.container = true, made.spacing = group.spacing;
        if (step.kind == GlassContainerStep::Kind::Materialize) made.progress = step.progress;
        for (std::size_t k = 0; k < step.elements.size(); ++k) {
            const Element& element = frame.elements[step.elements[k]];
            GlassShape shape = step.shapes[k];
            std::size_t owner = scene.hits.size();
            for (const std::uint64_t node : element.items) {
                if (const auto cut = kept.cuts.find(node); cut != kept.cuts.end()) shape.container = cut->second;
                const auto place = places.find(node);
                if (place == places.end()) continue;
                const std::size_t button = group.buttons[place->second];
                contents_[button] = {{element.contentOpacity, element.contentBlurRadius, element.contentScale[0], element.contentScale[4]},
                                     {at.x + element.frame.x + element.frame.width * 0.5 - element.contentShift.width, at.y + element.frame.y + element.frame.height * 0.5 - element.contentShift.height},
                                     {element.contentShift.width, element.contentShift.height}};
                if (element.transition == Element::Transition::None) contents_[button].effect.opacity = Faded(buttons[button]);
                if (owner != scene.hits.size()) {
                    made.joined.emplace_back(button, made.shapes.size());
                    continue;
                }
                owner = button;
                if (element.items.size() > 1) continue;
                // The flex goes on over the way.
                const GlassShape& flexed = group.shapes[place->second];
                const Rect& rest = scene.hits[button].glassFrame;
                shape.x += flexed.x - rest.x * scale, shape.y += flexed.y - rest.y * scale;
                shape.configuration.Width = std::max(shape.configuration.Width + flexed.configuration.Width - rest.width, 0.0);
                shape.configuration.Height = std::max(shape.configuration.Height + flexed.configuration.Height - rest.height, 0.0);
            }
            if (element.leaving) kept.left.insert(element.items.begin(), element.items.end());
            for (GlassButtonGlow lit : scene.glows) {
                if (lit.group != g || lit.button != owner) continue;
                lit.group = groups.size(), lit.shape = made.shapes.size(), lit.size = {shape.configuration.Width, shape.configuration.Height};
                glows.push_back(lit);
            }
            made.shapes.push_back(std::move(shape)), made.buttons.push_back(owner);
        }
        ResolveGroup(made, false);
        groups.push_back(std::move(made));
    }
    // What is on a glass that has gone is gone; a view whose glass went over to another fades as it does.
    for (const std::size_t button : group.buttons)
        if (!contents_.contains(button)) contents_[button] = {{kept.left.contains(buttons[button].node) ? 0.0 : Faded(buttons[button])}, {}, {}};
}

//@own: see the header
void GlassContainers::Step(GlassButtonScene& scene, Runtime::DrawSpan buttons, Point origin, double scale, double time) {
    ++pass_;
    contents_.clear();
    std::vector<GlassButtonGroup> groups;
    std::vector<GlassButtonGlow> glows;
    bool replaced = false;
    for (std::size_t g = 0; g < scene.groups.size(); ++g) {
        const GlassButtonGroup& group = scene.groups[g];
        const auto stay = [&] {
            for (GlassButtonGlow lit : scene.glows)
                if (lit.group == g) lit.group = groups.size(), glows.push_back(lit);
            groups.push_back(group);
        };
        if (!group.container || group.buttons.empty()) {
            stay();
            continue;
        }
        Kept& kept = kept_[DrawingOf(buttons[group.buttons.front()]).container->tag.get()];
        kept.pass = pass_;
        if (kept.animating) kept.container->Advance(std::max(time - *kept.now, 0.0));
        *kept.now = time;
        for (std::size_t i = 0; i < kept.due->size();) {
            if ((*kept.due)[i].time > time) {
                ++i;
                continue;
            }
            const std::function<void()> run = std::move((*kept.due)[i].action);
            kept.due->erase(kept.due->begin() + static_cast<std::ptrdiff_t>(i));
            Runtime::Transaction transaction;
            transaction.animation = Runtime::Animation::Default();
            Runtime::WithTransaction(transaction, run);
        }
        Give(kept, scene, group, buttons);
        kept.animating = kept.container->Animating();
        const bool leaving = std::ranges::any_of(group.buttons, [&](std::size_t b) { return buttons[b].leaving; });
        const bool joined = std::ranges::any_of(kept.container->Current().entries, [](const GlassContainer::Entry& entry) { return entry.items.size() > 1; });
        if (!kept.animating && !leaving) kept.left.clear(), std::erase_if(kept.cuts, [&](const auto& cut) { return !kept.changes.contains(cut.first); });
        if (!kept.animating && !leaving && !joined) {
            stay();
            continue;
        }
        Replace(kept, scene, g, buttons, origin, scale, groups, glows);
        replaced = true;
    }
    std::erase_if(kept_, [&](const auto& one) { return one.second.pass != pass_; });
    if (!replaced) return;
    scene.groups = std::move(groups), scene.glows = std::move(glows);
    for (GlassButtonOverlay& overlay : scene.overlays)
        if (const auto content = contents_.find(overlay.button); content != contents_.end()) overlay.effect = content->second.effect, overlay.centre = content->second.centre, overlay.shift = content->second.shift;
}

//@own: see the header
bool GlassContainers::Moving() const {
    return std::ranges::any_of(kept_, [](const auto& one) { return one.second.animating; });
}

} // namespace Glassier::Components
