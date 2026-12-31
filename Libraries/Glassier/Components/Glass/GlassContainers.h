#pragma once

// The glass containers of a leaf over time: each GlassEffectContainer's glasses, as their views were laid out, given to its
// GlassContainer::Container, and what that draws put in the scene in place of the glasses as laid out: a glass that comes out of another or goes
// back into it, one that materializes, and those of a union as one.
//
// A container at rest without a union leaves the scene as it was. The place of a glass is its view's settled one, so that a scroll, which moves
// them all, is no change.
//
// Open seams: LoneGlass (a glass outside a container comes and goes with its view's own fade), ContainerFirst (the glasses a container has
// when it is first drawn are there at once), GlassEffectFading (a container whose views fade out before its glass has gone leaves with them),
// ContainerSize (the container's size is taken as the room its glasses take).
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/GlassContainer.h>
#include <Glassier/Runtime/View.h>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace Glassier::Components {

class GlassContainers {
public:
    // A view's content while its glass comes or goes: about `centre`, in body points, then carried by `shift`. Its opacity is in place of its view's own fade.
    struct Content {
        GlassContentEffect effect;
        Point centre;
        Point shift;
    };

    // `buttons` are the scene's, in order; their `origin` in the body.
    void Step(GlassButtonScene& scene, Runtime::DrawSpan buttons, Point origin, double scale, double time);
    // A glass of one is on its way.
    bool Moving() const;
    // By button, for those of a container that is moving.
    const std::map<std::size_t, Content>& Contents() const { return contents_; }

private:
    struct Given {
        std::uint64_t node = 0;
        Rect frame;
        Material::Recipe::GlassConfiguration configuration;
        Runtime::GlassItemTags tags;
        bool operator==(const Given& other) const;
    };
    struct Due {
        double time = 0.0;
        std::function<void()> action;
    };
    struct Kept {
        std::unique_ptr<GlassContainer::Container> container;
        std::shared_ptr<std::vector<Due>> due = std::make_shared<std::vector<Due>>();
        std::shared_ptr<double> now = std::make_shared<double>(0.0);
        std::vector<Given> given;
        Point shift{};   // where the container's space has gone since its glasses were given
        std::map<std::uint64_t, std::shared_ptr<const Runtime::Transaction>> changes;
        std::map<std::uint64_t, std::optional<ContainerBounds>> cuts;
        std::set<std::uint64_t> left;   // the nodes whose glass was drawn leaving
        bool animating = false;
        std::uint64_t pass = 0;
    };
    void Give(Kept& kept, const GlassButtonScene& scene, const GlassButtonGroup& group, Runtime::DrawSpan buttons);
    void Replace(Kept& kept, const GlassButtonScene& scene, std::size_t group, Runtime::DrawSpan buttons, Point origin, double scale, std::vector<GlassButtonGroup>& groups,
                 std::vector<GlassButtonGlow>& glows);

    std::map<const int*, Kept> kept_;
    std::map<std::size_t, Content> contents_;
    std::uint64_t pass_ = 0;
};

} // namespace Glassier::Components
