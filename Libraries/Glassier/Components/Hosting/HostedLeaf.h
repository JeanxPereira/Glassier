#pragma once

// A hosted view's draw list as layers, one leaf after the other in the list's order, back to front: what comes later is drawn over what came
// before, whatever kind of control either is (Notes: SwiftUICore\DisplayListUpdater26B131.md). A leaf has layers of its own, found again by
// the node it is of, wherever the leaf is in the list by then.
//
// The glass buttons of a container, and those on a toolbar group's platter, are one glass and so one leaf: over the container's plain content,
// or under what is on the platter.
#include <Glassier/Components/GlassButtonLayers.h>
#include <Glassier/Components/LayerView.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/SearchFieldLayers.h>
#include <Glassier/Components/SliderLayers.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Runtime/View.h>

#include "Components/Glass/GlassContainers.h"
#include "Components/Hosting/EffectLayers.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <typeindex>
#include <vector>

namespace Glassier::Components {

// What a pass over the list is given.
struct LeafFrame {
    Render::Context& context;
    Render::LayerContext& layers;
    const std::shared_ptr<ControlFonts>& fonts;
    Point origin;
    Size body;
    double scale = 1.0;
    std::optional<double> time;   // none: at rest
    double now = 0.0;             // the time, or the last one there was
    const SwitchScene& switches;
    std::function<double(const Runtime::DrawItem&)> caret;   // the opacity of a field's caret
    Appearance appearance = Appearance::Light;
    bool formBoxes = true;   // false: a grouped Form's boxes are its owner's to draw
    const SymbolReplaces* replaces = nullptr;   // the symbols on their way to others
};

class HostedLeaf {
public:
    // The leaf's layers for its items, one or a glass's buttons, added to `order`.
    void Update(const LeafFrame& frame, Runtime::DrawSpan items, std::vector<Render::Layer*>& order);
    // A motion of the leaf's goes on, or a glass of it is between its schemes.
    bool Moving() const { return moving_ || (slider_ && slider_->NeedsFrame()) || (buttons_ && buttons_->Adapting()) || (field_ && field_->Adapting()) || (parts_ && parts_->Adapting()); }
    // When an adapting glass of it, or its owner's layers, want an Update again.
    std::optional<double> Due() const;
    std::uint64_t pass = 0;   // the last one it was drawn in
    // By item of the last Update, what the content of its glass is drawn with while the glasses of its container are on their way.
    const std::map<std::size_t, GlassContainers::Content>& Contents() const { return containers_.Contents(); }
    // By item of the last Update, where a glass whose flex is not at rest takes what is on it, in the list's points.
    const std::map<std::size_t, Runtime::DrawTransform>& Carried() const { return carried_; }
    // The layers of an item from `first` on in `order` put in what it is drawn in, up to the first group around it, which `group` is then.
    void Wrap(const LeafFrame& frame, const Runtime::DrawItem& item, std::size_t first, std::vector<Render::Layer*>& order, const Runtime::DrawEffect*& group);

private:
    void UpdateButtons(const LeafFrame& frame, Runtime::DrawSpan items, std::vector<Render::Layer*>& order);
    void UpdateOwn(const LeafFrame& frame, const Runtime::DrawItem& item, std::vector<Render::Layer*>& order);
    void UpdateParts(const LeafFrame& frame, const Runtime::DrawItem& shown, std::vector<Render::Layer*>& order);

    std::unique_ptr<GlassButtonLayers> buttons_;
    GlassContainers containers_;
    std::map<std::size_t, Runtime::DrawTransform> carried_;
    std::unique_ptr<SearchFieldLayers> field_;
    std::unique_ptr<SliderLayers> slider_;
    std::unique_ptr<ControlLayers> parts_;
    // A LayerView's: what its owner made, at its place, cut by what it is in.
    struct Own {
        std::type_index type;
        std::shared_ptr<void> layers;
        Render::Layer place = {};
        CutLayers cut = {};
    };
    std::unique_ptr<Own> own_;
    SpaceLayers space_;
    std::vector<std::unique_ptr<EffectLayers>> effects_;
    bool moving_ = false;
    std::optional<double> due_;   // the owner's layers'
};

// A leaf's items: where they are in the list, in its order.
using LeafItems = std::vector<std::size_t>;
// The leaves of a list in the order they are drawn.
std::vector<LeafItems> LeavesOf(Runtime::DrawSpan list);

class HostedLeaves {
public:
    // The roots of the leaves' layers in the order they are drawn. Those of nodes that are gone are kept until Reclaim, as they are still where
    // they were.
    std::vector<Render::Layer*> Update(const LeafFrame& frame, Runtime::DrawSpan list, const std::function<Render::Layer*(const Runtime::DrawItem&)>& given);
    void Reclaim() { last_.clear(), lastGroups_.clear(); }
    void Release() { leaves_.clear(), last_.clear(), groups_.clear(), lastGroups_.clear(); }
    bool Moving() const;
    std::optional<double> Due() const;

private:
    // A group's layer, and those of the effects around it.
    struct Group {
        EffectLayers own;
        std::vector<std::unique_ptr<EffectLayers>> around;
    };
    // By the group's node and how many times it was begun before in the list: a leaf that is drawn elsewhere parts it.
    using GroupKey = std::pair<std::uint64_t, std::size_t>;

    std::map<std::uint64_t, std::shared_ptr<HostedLeaf>> leaves_, last_;   // by each node of the leaf
    std::map<GroupKey, std::shared_ptr<Group>> groups_, lastGroups_;
    std::uint64_t pass_ = 0;
};

} // namespace Glassier::Components
