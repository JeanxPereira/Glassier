#pragma once

// What the components' layers share: frames, fills and contents set only where they differ, sublayers kept in an order, and a glass
// under a layer of its own so a component's parts keep their order around it (Glassier-Evidence
// Docs/Plans/2026-12-12-glassier-render-stage4-window.md, Task 9). Frames are points; contents images device pixels.
#include <Glassier/Components/GlassAdaptation.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <algorithm>
#include <cstddef>
#include <utility>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Render {
class Context;
}

namespace Glassier::Components {

// Bounds (0, 0, width, height) and the centre as position.
void SetLayerFrame(Render::Layer& layer, const Rect& frame);
// The background colour at `opacity`, premultiplied, and circular corners of `radius`, at most half the shorter side (CapsuleCorner, FillCorner).
void SetLayerFill(Render::Layer& layer, const Color& color, double opacity, double radius);
// The parent's sublayers made `wanted`, in order, front last; nothing is touched when they are.
void ArrangeSublayers(Render::Layer& parent, std::span<Render::Layer* const> wanted);

// A layer whose contents are an image at a place in device pixels: uploaded when `key` changes, moved alone when only the place does.
class ContentsLayer {
public:
    explicit ContentsLayer(Render::Context& context);
    void Show(const std::string& key, const Image& image, int x, int y, double scale);
    // The image stretched over a frame in points (the layer's resize gravity scales it).
    void Stretch(const std::string& key, const Image& image, const Rect& frame, double scale);
    // One that is a texture already, which stays its owner's.
    void Stretch(const std::string& key, Render::Texture* texture, int width, int height, const Rect& frame, double scale);
    Render::Layer& Root() { return layer_; }
    // A layer to mask the contents with, made on first use.
    Render::Layer& Mask() { return mask_; }
    // A sublayer that cuts the contents (a destOut fill), made on first use.
    Render::Layer& Cut() { return cut_; }
    int Uploads() const { return uploads_; }
    // What is shown now, so that an image that is dear to draw is not drawn again.
    const std::string& Key() const { return key_; }

private:
    std::unique_ptr<Render::Contents> contents_;
    Render::Layer mask_, cut_, layer_;   // the mask and the cut outlive the layer that holds them
    std::string key_;
    int uploads_ = 0;
};

// Layers kept by what they show from one frame to the next, so that one that moves in the order, as in a scroll, keeps its texture and is not
// uploaded again. A frame is Begin, a Take for each in order, End.
template <class T>
class KeyedLayers {
public:
    //@own: the last frame's become the ones to take
    void Begin() { last_.swap(now_), now_.clear(), at_ = 0; }

    // The one that showed `key`: at the same place of the order as a rule, else looked for from there on. One gone for some frames is kept a
    // while; the oldest of those of the same kind (a picture's key begins with p) is taken for a new key.
    //@own: a layer for a key
    template <class Make>
    T& Take(std::string key, const Make& make) {
        std::unique_ptr<T> found;
        for (std::size_t i = 0; i < last_.size() && !found; ++i) {
            const std::size_t j = (at_ + i) % last_.size();
            if (last_[j].layer && last_[j].key == key) found = std::move(last_[j].layer), at_ = j + 1;
        }
        const auto spare = [&](const auto& fits) {
            const auto one = std::ranges::find_if(spare_, fits);
            if (found || one == spare_.end()) return;
            found = std::move(one->layer);
            spare_.erase(one);
        };
        spare([&](const Kept& one) { return one.key == key; });
        if (spare_.size() >= kSpare) spare([&](const Kept& one) { return one.key.starts_with('p') == key.starts_with('p'); });
        if (!found) found = make();
        now_.push_back({std::move(key), std::move(found)});
        return *now_.back().layer;
    }

    //@own: what was not taken is kept as spare, the oldest let go
    void End() {
        for (Kept& one : last_)
            if (one.layer) spare_.push_back(std::move(one));
        last_.clear();
        if (spare_.size() > kSpare) spare_.erase(spare_.begin(), spare_.end() - static_cast<std::ptrdiff_t>(kSpare));
    }

    //@own: every layer let go
    void Clear() { last_.clear(), now_.clear(), spare_.clear(); }

private:
    static constexpr std::size_t kSpare = 32;
    struct Kept {
        std::string key;
        std::unique_ptr<T> layer;
    };
    std::vector<Kept> last_, now_, spare_;
    std::size_t at_ = 0;
};

// A GlassLayers under a layer of the parent's size. A scene whose first shape has GlassOptionAdaptive keeps its scheme by its backdrop's
// luma (Components::GlassAdaptation) at the host's time `now`: its shapes' Appearance is the environment's, and the glass resolves with the
// adapted one, a lone shape mixed from the other scheme while it changes (a container changes at once, seam AdaptingContainer). Without a
// time the option is dropped: the glass keeps the environment's scheme, as what its owner draws on it does.
class GlassGroupLayer {
public:
    void Update(Render::LayerContext& context, const GlassScene& scene, Size parent, std::optional<double> now = std::nullopt);
    Render::Layer& Root() { return layer_; }
    // The glass's backdrop layer, once it is drawn.
    Render::Layer* Backdrop() { return glass_.Drawn() ? &glass_.Root() : nullptr; }
    // The appearance the glass resolved with at the last Update, for what is drawn on it; none for a glass that does not adapt.
    std::optional<Appearance> Adapted() const;
    // The luminance that scheme was taken from, once one is known.
    std::optional<float> AdaptedLuminance() const { return adaptation_ ? adaptation_->Luminance() : std::nullopt; }
    // When an Update is wanted again for the adaptation alone (a settle timer).
    std::optional<double> AdaptationDue() const { return adaptation_ ? adaptation_->Due() : std::nullopt; }
    // The glass is between its schemes: frames are wanted.
    bool Adapting() const { return adaptation_ && adaptation_->Weight().has_value(); }

private:
    Render::Layer layer_;
    GlassLayers glass_;
    std::unique_ptr<GlassAdaptation> adaptation_;
};

// Layers cut at the bounds of the container they are in: each under a layer of its own that masks to those bounds and keeps the body's
// coordinates, so what is cut is placed as if it were not. A glass there is whole for its backdrop: only what is drawn of it is cut.
class CutLayers {
public:
    void Begin() { used_ = 0; }
    // What goes in the order for `layer`: itself without a container.
    Render::Layer* Under(Render::Layer& layer, const std::optional<ContainerBounds>& container);

private:
    std::vector<std::unique_ptr<Render::Layer>> cuts_;
    std::size_t used_ = 0;
};

// The one filter of a layer, a gaussian blur of the whole at a radius; none at 0.
void SetLayerBlur(Render::Layer& layer, double radius);
// A colour as part of a contents key, bit for bit.
std::string KeyOf(const Color& color);

} // namespace Glassier::Components
